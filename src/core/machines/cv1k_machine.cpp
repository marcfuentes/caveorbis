#include "machine_interface.hpp"
#include "../common/endian.hpp"
#include "../common/serial_eeprom.hpp"
#include "../common/spsc_queue.hpp"
#include "../cpu/sh3/sh3_state.hpp"
#include "../cpu/sh3/sh3_cache.hpp"
#include "../cpu/sh3/sh3_jit_x64.hpp"
#include "../video/ep1c12/ep1c12_frontend.hpp"
#include "../video/ep1c12/ep1c12_blitter.hpp"
#include "../audio/ymz770c/ymz770c.hpp"
#include "../audio/drc_resampler.hpp"
#include "../../platform/platform_interface.hpp"

#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace cave {

// K9F1G08 NAND Flash state machine (2048-byte pages + 64-byte OOB)
struct K9f1g08Nand {
    static constexpr u32 kPageSize = 2048;
    u8  cmd = 0xFF;
    u8  addr_cycle = 0;
    u32 page_addr = 0;
    u32 col_addr = 0;

    void reset() {
        cmd = 0xFF;
        addr_cycle = 0;
        page_addr = 0;
        col_addr = 0;
    }

    void write_cmd(u8 c) {
        cmd = c;
        addr_cycle = 0;
        if (c == 0xFF) reset();
    }

    void write_addr(u8 a) {
        if (addr_cycle == 0) col_addr = (col_addr & 0xFF00u) | a;
        else if (addr_cycle == 1) col_addr = (col_addr & 0x00FFu) | ((a & 0x0Fu) << 8);
        else if (addr_cycle == 2) page_addr = (page_addr & 0xFFFF00u) | a;
        else if (addr_cycle == 3) page_addr = (page_addr & 0xFF00FFu) | (static_cast<u32>(a) << 8);
        else if (addr_cycle == 4) page_addr = (page_addr & 0x00FFFFu) | (static_cast<u32>(a) << 16);
        addr_cycle++;
    }

    u8 read_data(const std::vector<u8>& flash) {
        if (cmd == 0x70) return 0xC0; // Ready + Not Write-Protected
        if (cmd == 0x90) {            // Samsung K9F1G08 ID: 0xEC, 0xF1
            const u8 id = (col_addr == 0) ? 0xEC : 0xF1;
            col_addr++;
            return id;
        }
        if (flash.empty()) return 0xFF;
        const std::size_t ofs = (static_cast<std::size_t>(page_addr) * kPageSize + col_addr) % flash.size();
        col_addr++;
        return flash[ofs];
    }
};

class Cv1kMachine final : public MachineInterface {
public:
    static constexpr u32 kCpuClockHz = 102400000u; // Fixed 102.4 MHz (12.8 MHz x 8)
    static constexpr double kRefreshHz = Ep1c12Frontend::kRefreshHz; // 60.01838 Hz
    static constexpr s64 kCyclesPerFrame = static_cast<s64>(kCpuClockHz / kRefreshHz);
    static constexpr std::size_t kVramBytes = 64 * 1024 * 1024;
    static constexpr std::size_t kDirtyPageSize = 64 * 1024;
    static constexpr std::size_t kNumDirtyPages = kVramBytes / kDirtyPageSize; // 1024 pages

    Cv1kMachine() {
        sdram_.resize(16 * 1024 * 1024, 0);
        ddr_vram_.resize(kVramBytes, 0);
        vram_dirty_.resize(kNumDirtyPages, 0);
        fb_.resize(Ep1c12Blitter::kWidth * Ep1c12Blitter::kHeight, 0);
        audio_tmp_.resize(1024 * 2, 0);

        sh3_init(cpu_);
        cpu_.bus.ctx = this;
        cpu_.bus.read8 = &Cv1kMachine::s_read8;
        cpu_.bus.read16 = &Cv1kMachine::s_read16;
        cpu_.bus.read32 = &Cv1kMachine::s_read32;
        cpu_.bus.write8 = &Cv1kMachine::s_write8;
        cpu_.bus.write16 = &Cv1kMachine::s_write16;
        cpu_.bus.write32 = &Cv1kMachine::s_write32;
        cpu_.bus.cache_flush = &Cv1kMachine::s_cache_flush;
        cpu_.bus.ifetch_penalty = &Cv1kMachine::s_ifetch_penalty;

        eeprom_.clear_memory();
        jit_.init();
        resampler_.configure(48000.0, 48000.0, SyncMode::VSyncLock60Hz, kRefreshHz);

        // Start dedicated Core 1 Thread_Video for asynchronous EP1C12 rasterization
        video_worker_ = std::thread([this]() {
            PlatformThreads::pin_to_core(1);
            Ep1c12BlitCommand cmd{};
            while (true) {
                if (blit_queue_.pop(cmd)) {
                    ep_blitter_.execute_command_simd(cmd, ddr_vram_.data(), ddr_vram_.size(), fb_.data());
                    if (pending_blits_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                        std::lock_guard<std::mutex> lk(fence_mtx_);
                        fence_cv_.notify_all();
                    }
                } else {
                    std::unique_lock<std::mutex> lk(worker_mtx_);
                    if (!worker_running_.load(std::memory_order_acquire) && blit_queue_.empty()) {
                        break;
                    }
                    worker_cv_.wait(lk, [this]() {
                        return !worker_running_.load(std::memory_order_acquire) || !blit_queue_.empty();
                    });
                }
            }
        });
    }

    ~Cv1kMachine() override {
        fence_blitter();
        if (!eeprom_path_.empty()) eeprom_.save_to_file(eeprom_path_);
        {
            std::lock_guard<std::mutex> lk(worker_mtx_);
            worker_running_.store(false, std::memory_order_release);
        }
        worker_cv_.notify_all();
        if (video_worker_.joinable()) video_worker_.join();
        jit_.shutdown();
    }

    bool load_rom(const RomArchive& archive, const std::string& set_name) override {
        yoko_ = (set_name == "deathsml" || set_name == "dsmbl" || set_name == "akaikatana" ||
                 set_name == "akatana");
        // Really release the previous game's memory before copying the new ROM
        std::vector<u8>().swap(nor_flash_);
        std::vector<u8>().swap(nand_flash_);
        std::vector<u8>().swap(sound_rom_);

        // Classify by exact name (no extension): MAME uses u4 (NOR), u2 (NAND), u23/u24 (sound).
        // find("u2") used to be used, which also matched u23/u24 and overwrote the NAND with the audio,
        // and every match made an extra full copy of the ROM.
        auto stem_of = [](const std::string& name) {
            std::size_t b = name.find_last_of("/\\");
            std::string st = (b == std::string::npos) ? name : name.substr(b + 1);
            const std::size_t dot = st.find('.');
            if (dot != std::string::npos) st.resize(dot);
            for (char& ch : st) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return st;
        };
        const RomEntry* nor = nullptr;
        const RomEntry* nand = nullptr;
        const RomEntry* snd_lo = nullptr;
        const RomEntry* snd_hi = nullptr;
        for (const auto& e : archive.entries()) {
            const std::string st = stem_of(e.name);
            if (st == "u4" || st.find("nor") != std::string::npos) { if (!nor) nor = &e; }
            else if (st == "u2" || st.find("nand") != std::string::npos) { if (!nand) nand = &e; }
            else if (st == "u23" || st.find("ymz") != std::string::npos || st.find("snd") != std::string::npos) { if (!snd_lo) snd_lo = &e; }
            else if (st == "u24") { if (!snd_hi) snd_hi = &e; }
        }
        if (!nor) {
            // Fallback: first reasonable entry (<= 16 MB) that is neither NAND nor sound
            for (const auto& e : archive.entries()) {
                if (&e != nand && &e != snd_lo && &e != snd_hi && e.data.size() <= 16u * 1024u * 1024u) {
                    nor = &e;
                    break;
                }
            }
        }
        if (nor) nor_flash_ = nor->data;
        if (nand) nand_flash_ = nand->data;
        if (snd_lo || snd_hi) {
            const std::size_t lo_sz = snd_lo ? snd_lo->data.size() : 0;
            const std::size_t hi_sz = snd_hi ? snd_hi->data.size() : 0;
            sound_rom_.resize(lo_sz + hi_sz);
            if (lo_sz) std::memcpy(sound_rom_.data(), snd_lo->data.data(), lo_sz);
            if (hi_sz) std::memcpy(sound_rom_.data() + lo_sz, snd_hi->data.data(), hi_sz);
        }
        if (nor_flash_.size() < 0x1000) nor_flash_.resize(0x400000, 0);
        ymz_.init(sound_rom_.data(), sound_rom_.size());
#ifdef CAVEORBIS_PLATFORM_PS4
        eeprom_path_ = "/data/caveorbis/saves/" + set_name + ".eeprom";
#else
        eeprom_path_.clear();
#endif
        eeprom_.clear_memory();
        if (!eeprom_path_.empty()) eeprom_.load_from_file(eeprom_path_);
        reset();
        return true;
    }

    void reset() override {
        fence_blitter();
        std::fill(sdram_.begin(), sdram_.end(), 0);
        std::fill(ddr_vram_.begin(), ddr_vram_.end(), 0);
        std::fill(vram_dirty_.begin(), vram_dirty_.end(), 0);
        cache_.reset();
        ep_front_.reset();
        nand_.reset();
        eeprom_.reset();
        ymz_.reset();
        jit_.invalidate_all();
        sh3_reset(cpu_);
    }

    void run_frame(u16 input_p1, u16 input_p2, const MachineConfig& cfg) override {
        p1_input_ = input_p1;
        p2_input_ = input_p2;
        active_cfg_ = cfg;

        // Granular slice/event scheduler: advance EP1C12 every <= 256 cycles or exact blit completion
        constexpr s64 kMaxSliceCycles = 256;
        s64 remaining = kCyclesPerFrame;
        while (remaining > 0) {
            const s64 next_ev = static_cast<s64>(ep_front_.next_event_cycles(static_cast<u32>(kMaxSliceCycles)));
            const s64 slice = std::min(remaining, next_ev);
            const u64 before = cpu_.total_cycles;
            jit_.execute(cpu_, slice);
            const u32 elapsed = static_cast<u32>(cpu_.total_cycles - before);
            ep_front_.advance_cycles(elapsed);
            if (ep_front_.consume_irq()) {
                sh3_raise_irq(cpu_, 1);
            }
            remaining -= slice;
        }
        sh3_raise_irq(cpu_, 2); // Frame VBlank IRQ

        if (!cfg.headless) {
            fence_blitter(); // Ensure Core 1 finishes current frame before presentation
        } else {
            blit_queue_.clear();
            pending_blits_.store(0, std::memory_order_release);
        }
    }

    void generate_audio(s16* out_stereo_48k, std::size_t num_frames) override {
        if (!out_stereo_48k || num_frames == 0) return;
        const std::size_t in_frames = std::min<std::size_t>(num_frames, 1024);
        ymz_.generate_samples(audio_tmp_.data(), in_frames, 48000.0, active_cfg_.la4708_filter);
        resampler_.process(audio_tmp_.data(), in_frames, out_stereo_48k, num_frames);
    }

    const u16* framebuffer_rgb555() const override { return fb_.data(); }
    u32 width() const override { return Ep1c12Blitter::kWidth; }
    u32 height() const override { return Ep1c12Blitter::kHeight; }
    double native_refresh_hz() const override { return kRefreshHz; }
    Orientation default_orientation() const override {
        return yoko_ ? Orientation::Yoko : Orientation::TateCCW;
    }

    // Dirty-page Save State size: CPU + SDRAM + dirty VRAM page bitmap + modified 64 KB VRAM pages
    std::size_t state_size() const override {
        std::size_t dirty_cnt = 0;
        for (u8 d : vram_dirty_) if (d) dirty_cnt++;
        return sizeof(Sh3State) + sizeof(K9f1g08Nand) + sdram_.size() +
               kNumDirtyPages + dirty_cnt * kDirtyPageSize;
    }

    bool serialize_state(std::vector<u8>& out) const override {
        const_cast<Cv1kMachine*>(this)->fence_blitter();
        out.resize(state_size());
        u8* p = out.data();
        std::memcpy(p, &cpu_, sizeof(cpu_)); p += sizeof(cpu_);
        std::memcpy(p, &nand_, sizeof(nand_)); p += sizeof(nand_);
        std::memcpy(p, sdram_.data(), sdram_.size()); p += sdram_.size();
        std::memcpy(p, vram_dirty_.data(), kNumDirtyPages); p += kNumDirtyPages;
        for (std::size_t i = 0; i < kNumDirtyPages; ++i) {
            if (vram_dirty_[i]) {
                std::memcpy(p, ddr_vram_.data() + i * kDirtyPageSize, kDirtyPageSize);
                p += kDirtyPageSize;
            }
        }
        return true;
    }

    bool deserialize_state(const std::vector<u8>& in) override {
        const std::size_t min_sz = sizeof(Sh3State) + sizeof(K9f1g08Nand) + sdram_.size() + kNumDirtyPages;
        if (in.size() < min_sz) return false;
        fence_blitter();
        const u8* p = in.data();
        Sh3State saved{};
        std::memcpy(&saved, p, sizeof(saved)); p += sizeof(saved);
        saved.bus = cpu_.bus;
        cpu_ = saved;
        std::memcpy(&nand_, p, sizeof(nand_)); p += sizeof(nand_);
        std::memcpy(sdram_.data(), p, sdram_.size()); p += sdram_.size();
        std::memcpy(vram_dirty_.data(), p, kNumDirtyPages); p += kNumDirtyPages;

        for (std::size_t i = 0; i < kNumDirtyPages; ++i) {
            if (vram_dirty_[i]) {
                if (static_cast<std::size_t>(p - in.data()) + kDirtyPageSize > in.size()) return false;
                std::memcpy(ddr_vram_.data() + i * kDirtyPageSize, p, kDirtyPageSize);
                p += kDirtyPageSize;
            }
        }
        jit_.invalidate_all();
        return true;
    }

    void mark_vram_dirty(u32 vram_offset) {
        const std::size_t page = (vram_offset % kVramBytes) / kDirtyPageSize;
        vram_dirty_[page] = 1;
    }

private:
    void fence_blitter() {
        if (pending_blits_.load(std::memory_order_acquire) == 0) return;
        std::unique_lock<std::mutex> lk(fence_mtx_);
        fence_cv_.wait(lk, [this]() {
            return pending_blits_.load(std::memory_order_acquire) == 0;
        });
    }

    static u32 s_ifetch_penalty(void* ctx, u32 vaddr, u64 cycle) {
        auto* m = static_cast<Cv1kMachine*>(ctx);
        u32 pen = 0;
        m->cache_.access_ifetch(vaddr, cycle, m->cpu_.wcr1, m->cpu_.wcr2, pen);
        return pen;
    }

    static void s_cache_flush(void* ctx, u32 vaddr, u32 val) {
        auto* m = static_cast<Cv1kMachine*>(ctx);
        m->cache_.handle_memory_mapped_write(vaddr, val);
        m->jit_.invalidate_all();
    }

    static u8 s_read8(void* ctx, u32 phys, bool uncached, u32& pen) {
        auto* m = static_cast<Cv1kMachine*>(ctx);
        pen = 0;
        if (!uncached) m->cache_.access(phys, false, pen, m->cpu_.total_cycles, m->cpu_.wcr1, m->cpu_.wcr2);
        else pen = Sh3Cache::uncached_wcr_penalty(phys, false, 1u, m->cpu_.wcr1, m->cpu_.wcr2);

        if (phys < m->nor_flash_.size()) return m->nor_flash_[phys];
        if (phys >= 0x0C000000u && phys < 0x0D000000u) return m->sdram_[phys - 0x0C000000u];
        if (phys >= 0x10000000u && phys <= 0x10000007u) return m->nand_.read_data(m->nand_flash_);
        if (phys == 0x10C00000u) {
            const u8 base = static_cast<u8>(m->p1_input_ & 0x7F);
            return static_cast<u8>(base | (m->eeprom_.read_do() ? 0x80u : 0x00u));
        }
        if (phys == 0x10C00001u) return static_cast<u8>(m->p2_input_ & 0xFF);
        return 0;
    }

    static u16 s_read16(void* ctx, u32 phys, bool uncached, u32& pen) {
        auto* m = static_cast<Cv1kMachine*>(ctx);
        pen = 0;
        if (!uncached) m->cache_.access(phys, false, pen, m->cpu_.total_cycles, m->cpu_.wcr1, m->cpu_.wcr2);
        else pen = Sh3Cache::uncached_wcr_penalty(phys, false, 2u, m->cpu_.wcr1, m->cpu_.wcr2);

        if (phys + 1 < m->nor_flash_.size()) return read_be16(&m->nor_flash_[phys]);
        if (phys >= 0x0C000000u && phys + 1 < 0x0D000000u) return read_be16(&m->sdram_[phys - 0x0C000000u]);
        return static_cast<u16>((s_read8(ctx, phys, uncached, pen) << 8) | s_read8(ctx, phys + 1, uncached, pen));
    }

    static u32 s_read32(void* ctx, u32 phys, bool uncached, u32& pen) {
        auto* m = static_cast<Cv1kMachine*>(ctx);
        pen = 0;
        if (!uncached) m->cache_.access(phys, false, pen, m->cpu_.total_cycles, m->cpu_.wcr1, m->cpu_.wcr2);
        else pen = Sh3Cache::uncached_wcr_penalty(phys, false, 4u, m->cpu_.wcr1, m->cpu_.wcr2);

        if (phys + 3 < m->nor_flash_.size()) return read_be32(&m->nor_flash_[phys]);
        if (phys >= 0x0C000000u && phys + 3 < 0x0D000000u) return read_be32(&m->sdram_[phys - 0x0C000000u]);
        if (phys >= 0x18000000u && phys <= 0x18000057u) {
            return m->ep_front_.read_reg(phys - 0x18000000u);
        }
        return (static_cast<u32>(s_read16(ctx, phys, uncached, pen)) << 16) |
               s_read16(ctx, phys + 2, uncached, pen);
    }

    static void s_write8(void* ctx, u32 phys, u8 val, bool uncached, u32& pen) {
        auto* m = static_cast<Cv1kMachine*>(ctx);
        pen = 0;
        if (!uncached) m->cache_.access(phys, true, pen, m->cpu_.total_cycles, m->cpu_.wcr1, m->cpu_.wcr2);
        else pen = Sh3Cache::uncached_wcr_penalty(phys, true, 1u, m->cpu_.wcr1, m->cpu_.wcr2);

        if (phys >= 0x0C000000u && phys < 0x0D000000u) {
            m->sdram_[phys - 0x0C000000u] = val;
        } else if (phys == 0x10000000u) {
            m->nand_.write_cmd(val);
        } else if (phys == 0x10000004u) {
            m->nand_.write_addr(val);
        } else if (phys >= 0x10400000u && phys <= 0x10400007u) {
            pen += 6; // Uncached YMZ770C bus penalty
            m->ymz_.write_reg(phys - 0x10400000u, val);
        } else if (phys == 0x10C00000u || phys == 0x10C00004u) {
            const bool cs = (val & 0x04u) != 0;
            const bool sk = (val & 0x02u) != 0;
            const bool di = (val & 0x01u) != 0;
            m->eeprom_.write_lines(cs, sk, di);
        }
    }

    static void s_write16(void* ctx, u32 phys, u16 val, bool uncached, u32& pen) {
        auto* m = static_cast<Cv1kMachine*>(ctx);
        pen = 0;
        if (!uncached) m->cache_.access(phys, true, pen, m->cpu_.total_cycles, m->cpu_.wcr1, m->cpu_.wcr2);
        else pen = Sh3Cache::uncached_wcr_penalty(phys, true, 2u, m->cpu_.wcr1, m->cpu_.wcr2);

        if (phys >= 0x0C000000u && phys + 1 < 0x0D000000u) {
            write_be16(&m->sdram_[phys - 0x0C000000u], val);
            return;
        }
        s_write8(ctx, phys, static_cast<u8>(val >> 8), uncached, pen);
        s_write8(ctx, phys + 1, static_cast<u8>(val & 0xFF), uncached, pen);
    }

    static void s_write32(void* ctx, u32 phys, u32 val, bool uncached, u32& pen) {
        auto* m = static_cast<Cv1kMachine*>(ctx);
        pen = 0;
        if (!uncached) m->cache_.access(phys, true, pen, m->cpu_.total_cycles, m->cpu_.wcr1, m->cpu_.wcr2);
        else pen = Sh3Cache::uncached_wcr_penalty(phys, true, 4u, m->cpu_.wcr1, m->cpu_.wcr2);

        if (phys >= 0x0C000000u && phys + 3 < 0x0D000000u) {
            write_be32(&m->sdram_[phys - 0x0C000000u], val);
            return;
        }
        if (phys >= 0x18000000u && phys <= 0x18000057u) {
            const u32 ofs = phys - 0x18000000u;
            m->ep_front_.write_reg(ofs, val);
            if (ofs == 0x00) {
                Ep1c12BlitCommand cmd{};
                cmd.src_addr = m->ep_front_.read_reg(0x04);
                cmd.dst_x = static_cast<s32>(m->ep_front_.read_reg(0x08) & 0x3FF);
                cmd.dst_y = static_cast<s32>(m->ep_front_.read_reg(0x0C) & 0x3FF);
                cmd.width = std::max(1u, m->ep_front_.read_reg(0x10) & 0x3FF);
                cmd.height = std::max(1u, m->ep_front_.read_reg(0x14) & 0x3FF);
                pen += m->ep_front_.submit_command(cmd, m->active_cfg_.slowdown);
                if (!m->active_cfg_.headless && m->blit_queue_.push(cmd)) {
                    m->pending_blits_.fetch_add(1, std::memory_order_release);
                    m->worker_cv_.notify_one();
                }
            } else if (ofs == 0x18) {
                // VRAM write port: fence blitter before modifying VRAM + track dirty page
                m->fence_blitter();
                const u32 vram_ofs = m->ep_front_.read_reg(0x1C) % kVramBytes;
                if (vram_ofs + 4 <= kVramBytes) {
                    write_be32(m->ddr_vram_.data() + vram_ofs, val);
                    m->mark_vram_dirty(vram_ofs);
                }
            }
        }
    }

    Sh3State cpu_{};
    Sh3Cache cache_{};
    Sh3JitX64 jit_{};
    K9f1g08Nand nand_{};
    SerialEeprom93C46 eeprom_{};
    std::string eeprom_path_;
    Ep1c12Frontend ep_front_{};
    Ep1c12Blitter ep_blitter_{};
    Ymz770c ymz_{};
    DrcResampler resampler_{};
    MachineConfig active_cfg_{};

    SpscQueue<Ep1c12BlitCommand, 4096> blit_queue_{};
    std::atomic<u32> pending_blits_{0};
    std::atomic<bool> worker_running_{true};
    std::mutex worker_mtx_;
    std::condition_variable worker_cv_;
    std::mutex fence_mtx_;
    std::condition_variable fence_cv_;
    std::thread video_worker_{};

    bool yoko_ = false;
    u16 p1_input_ = 0xFFFF;
    u16 p2_input_ = 0xFFFF;
    std::vector<u8> nor_flash_, nand_flash_, sound_rom_;
    std::vector<u8> sdram_, ddr_vram_, vram_dirty_;
    std::vector<u16> fb_;
    std::vector<s16> audio_tmp_;
};

std::unique_ptr<MachineInterface> create_cv1k_machine() {
    return std::make_unique<Cv1kMachine>();
}

} // namespace cave
