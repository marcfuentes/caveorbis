#include "machine_interface.hpp"
#include "igs027a_sim.hpp"
#include "../common/endian.hpp"
#include "../video/pgm_vdp/pgm_vdp.hpp"
#include "../audio/ics2115/ics2115.hpp"
#include "../audio/drc_resampler.hpp"
#include "../cpu/m68k/m68k.hpp"
#include "z80/z80.h"

#include <cstring>
#include <memory>
#include <vector>

namespace cave {

void pgm_decrypt_cave_rom(std::vector<u8>& rom, const std::string& set_name);

class PgmMachine final : public MachineInterface {
public:
    static constexpr double kRefreshHz = 59.17;
    static constexpr int32_t k68kCyclesPerFrame = static_cast<int32_t>(20000000.0 / kRefreshHz);
    static constexpr int32_t kZ80CyclesPerFrame = static_cast<int32_t>(8468000.0 / kRefreshHz);

    PgmMachine() {
        main_ram_.resize(0x20000, 0);
        z80_ram_.resize(0x10000, 0);
        pal_ram_.resize(0x1000, 0);
        bg_vram_.resize(0x1000, 0);
        tx_vram_.resize(0x1000, 0);
        spr_ram_.resize(0x2000, 0);
        fb_.resize(PgmVdp::kWidth * PgmVdp::kHeight, 0);
        audio_tmp_.resize(1024 * 2, 0);

        m68k_init(&m68k_);
        m68k_.ctx = this;
        m68k_.read8 = &PgmMachine::s_read8;
        m68k_.read16 = &PgmMachine::s_read16;
        m68k_.read32 = &PgmMachine::s_read32;
        m68k_.write8 = &PgmMachine::s_write8;
        m68k_.write16 = &PgmMachine::s_write16;
        m68k_.write32 = &PgmMachine::s_write32;

        z80_init(&z80_);
        z80_.ctx = this;
        z80_.read_mem = &PgmMachine::z_read;
        z80_.write_mem = &PgmMachine::z_write;

        resampler_.configure(33075.0, 48000.0, SyncMode::VSyncLock60Hz, kRefreshHz);
    }

    bool load_rom(const RomArchive& archive, const std::string& set_name) override {
        prog_rom_.clear();
        for (const auto& e : archive.entries()) {
            if (e.name.find("prog") != std::string::npos || prog_rom_.empty()) prog_rom_ = e.data;
            if (e.name.find("snd") != std::string::npos || e.name.find("wave") != std::string::npos) wave_rom_ = e.data;
            if (e.name.find("tile") != std::string::npos) tile_rom_ = e.data;
            if (e.name.find("spr") != std::string::npos) spr_rom_ = e.data;
        }
        if (prog_rom_.size() < 8) prog_rom_.resize(0x200000, 0);
        pgm_decrypt_cave_rom(prog_rom_, set_name);
        u32 gid = (set_name == "ket") ? 0x01u : (set_name == "espgal" ? 0x02u : 0x03u);
        igs027a_.reset(gid);
        vdp_.init(tile_rom_.data(), tile_rom_.size(), spr_rom_.data(), spr_rom_.size());
        ics_.init(wave_rom_.data(), wave_rom_.size());
        reset();
        return true;
    }

    void reset() override {
        std::fill(main_ram_.begin(), main_ram_.end(), 0);
        std::fill(z80_ram_.begin(), z80_ram_.end(), 0);
        m68k_pulse_reset(&m68k_);
        z80_reset(&z80_);
        ics_.reset();
    }

    void run_frame(u16 input_p1, u16 input_p2, const MachineConfig& cfg) override {
        p1_input_ = input_p1;
        p2_input_ = input_p2;
        m68k_execute(&m68k_, k68kCyclesPerFrame);
        m68k_set_irq(&m68k_, 6);
        z80_execute(&z80_, kZ80CyclesPerFrame);

        if (!cfg.headless) {
            vdp_.render_frame(pal_ram_.data(), bg_vram_.data(), tx_vram_.data(), spr_ram_.data(), fb_.data());
        }
    }

    void generate_audio(s16* out_stereo_48k, std::size_t num_frames) override {
        if (!out_stereo_48k || num_frames == 0) return;
        const std::size_t in_frames = std::min<std::size_t>(num_frames, 1024);
        ics_.generate_samples(audio_tmp_.data(), in_frames, 33075.0);
        resampler_.process(audio_tmp_.data(), in_frames, out_stereo_48k, num_frames);
    }

    const u16* framebuffer_rgb555() const override { return fb_.data(); }
    u32 width() const override { return PgmVdp::kWidth; }
    u32 height() const override { return PgmVdp::kHeight; }
    double native_refresh_hz() const override { return kRefreshHz; }
    Orientation default_orientation() const override { return Orientation::TateCCW; }

    std::size_t state_size() const override {
        return sizeof(m68k_state_t) + sizeof(z80_state_t) + main_ram_.size() + z80_ram_.size();
    }

    bool serialize_state(std::vector<u8>& out) const override {
        out.resize(state_size());
        u8* p = out.data();
        std::memcpy(p, &m68k_, sizeof(m68k_)); p += sizeof(m68k_);
        std::memcpy(p, &z80_, sizeof(z80_)); p += sizeof(z80_);
        std::memcpy(p, main_ram_.data(), main_ram_.size()); p += main_ram_.size();
        std::memcpy(p, z80_ram_.data(), z80_ram_.size());
        return true;
    }

    bool deserialize_state(const std::vector<u8>& in) override {
        if (in.size() < state_size()) return false;
        const u8* p = in.data();
        m68k_state_t m_saved{};
        std::memcpy(&m_saved, p, sizeof(m_saved)); p += sizeof(m_saved);
        m_saved.ctx = this;
        m_saved.read8 = &PgmMachine::s_read8;
        m_saved.read16 = &PgmMachine::s_read16;
        m_saved.read32 = &PgmMachine::s_read32;
        m_saved.write8 = &PgmMachine::s_write8;
        m_saved.write16 = &PgmMachine::s_write16;
        m_saved.write32 = &PgmMachine::s_write32;
        m68k_ = m_saved;

        z80_state_t z_saved{};
        std::memcpy(&z_saved, p, sizeof(z_saved)); p += sizeof(z_saved);
        z_saved.ctx = this;
        z_saved.read_mem = &PgmMachine::z_read;
        z_saved.write_mem = &PgmMachine::z_write;
        z80_ = z_saved;

        std::memcpy(main_ram_.data(), p, main_ram_.size()); p += main_ram_.size();
        std::memcpy(z80_ram_.data(), p, z80_ram_.size());
        return true;
    }

private:
    static u8 s_read8(void* ctx, u32 addr) {
        auto* m = static_cast<PgmMachine*>(ctx);
        addr &= 0xFFFFFFu;
        if (addr < m->prog_rom_.size()) return m->prog_rom_[addr];
        if (addr >= 0x800000 && addr < 0x820000) return m->main_ram_[addr - 0x800000];
        if (addr == 0xC00000) return static_cast<u8>(m->p1_input_ & 0xFF);
        if (addr == 0xC00002) return static_cast<u8>(m->p2_input_ & 0xFF);
        return 0xFF;
    }
    static u16 s_read16(void* ctx, u32 addr) {
        auto* m = static_cast<PgmMachine*>(ctx);
        addr &= 0xFFFFFFu;
        if (addr >= 0xD00000 && addr < 0xD01000) {
            return m->igs027a_.read_shared((addr - 0xD00000) >> 1);
        }
        return static_cast<u16>((s_read8(ctx, addr) << 8) | s_read8(ctx, addr + 1));
    }
    static u32 s_read32(void* ctx, u32 addr) {
        return (static_cast<u32>(s_read16(ctx, addr)) << 16) | s_read16(ctx, addr + 2);
    }
    static void s_write8(void* ctx, u32 addr, u8 val) {
        auto* m = static_cast<PgmMachine*>(ctx);
        addr &= 0xFFFFFFu;
        if (addr >= 0x800000 && addr < 0x820000) m->main_ram_[addr - 0x800000] = val;
        else if (addr >= 0xC00000 && addr <= 0xC00007) m->ics_.write_reg(addr & 3, val);
    }
    static void s_write16(void* ctx, u32 addr, u16 val) {
        auto* m = static_cast<PgmMachine*>(ctx);
        addr &= 0xFFFFFFu;
        if (addr >= 0xD00000 && addr < 0xD01000) {
            m->igs027a_.write_shared((addr - 0xD00000) >> 1, val);
            return;
        }
        s_write8(ctx, addr, static_cast<u8>(val >> 8));
        s_write8(ctx, addr + 1, static_cast<u8>(val & 0xFF));
    }
    static void s_write32(void* ctx, u32 addr, u32 val) {
        s_write16(ctx, addr, static_cast<u16>(val >> 16));
        s_write16(ctx, addr + 2, static_cast<u16>(val & 0xFFFF));
    }

    static u8 z_read(void* ctx, u16 addr) {
        return static_cast<PgmMachine*>(ctx)->z80_ram_[addr];
    }
    static void z_write(void* ctx, u16 addr, u8 val) {
        static_cast<PgmMachine*>(ctx)->z80_ram_[addr] = val;
    }

    m68k_state_t m68k_{};
    z80_state_t z80_{};
    Igs027aSim igs027a_{};
    PgmVdp vdp_{};
    Ics2115 ics_{};
    DrcResampler resampler_{};
    u16 p1_input_ = 0xFFFF;
    u16 p2_input_ = 0xFFFF;

    std::vector<u8> prog_rom_, wave_rom_, tile_rom_, spr_rom_;
    std::vector<u8> main_ram_, z80_ram_;
    std::vector<u16> pal_ram_, spr_ram_, fb_;
    std::vector<u32> bg_vram_, tx_vram_;
    std::vector<s16> audio_tmp_;
};

std::unique_ptr<MachineInterface> create_pgm_machine() {
    return std::make_unique<PgmMachine>();
}

} // namespace cave
