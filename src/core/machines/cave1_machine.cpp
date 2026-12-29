#include "machine_interface.hpp"
#include "../common/serial_eeprom.hpp"
#include "../cpu/m68k/m68k.hpp"
#include "../video/cave1_vdp/cave1_vdp.hpp"
#include "../audio/okim6295/okim6295.hpp"
#include "../audio/ymz280b/ymz280b.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <type_traits>
#include <vector>

namespace cave {

// CAVE 68000 boards (DonPachi, DoDonPachi, Dangun Feveron, ESP Ra.De., Guwange). Each game is an entry of the
// kBoards table: memory map, graphics formats, sound chip and inputs. Reference: MAME's cave.cpp (BSD-3-Clause) and
// spelunkomp's frame rate notes (GPL-3.0).
namespace {

enum class Kind : u8 {
    Rom, Ram, Sprite, Vram, LayerRegs, VideoRegs, IrqCause, Palette, OkiA, OkiB, OkiBank, Ymz, In0, In1, EepromW
};
struct Region { u32 base, size; Kind kind; u8 arg; };

enum class Id : u8 { DonPachi, DoDonPachi, DanguFeveron, EspRade, Guwange };

struct Board {
    const char* set;
    Id id;
    bool ymz;                // YMZ280B; otherwise 2 x OKI M6295 + NMK112
    bool irq013;             // IRQ cause register in the format of the 013 chip's boards
    bool unknown_irq_at_reset;
    bool layer_full[3];      // layer with 16x16 tiles, line RAM and 8x8 tiles (otherwise 8x8 only)
    u8 layers;
    u8 layer_bpp[3];
    Cave1Vdp::Config vdp;
    u32 palette_entries;
    std::vector<Region> map;
};

const std::vector<Board>& boards() {
    using K = Kind;
    static const std::vector<Board> b = {
        {"donpachi", Id::DonPachi, false, false, false, {true, true, false}, 3, {4, 4, 4},
         {false, 16, 0x400, 16, 0x7F0, 0x7FF}, 0x800,
         {{0x000000, 0x80000, K::Rom, 0}, {0x100000, 0x10000, K::Ram, 0}, {0x200000, 0x8000, K::Vram, 1},
          {0x300000, 0x8000, K::Vram, 0}, {0x400000, 0x8000, K::Vram, 2}, {0x500000, 0x10000, K::Sprite, 0},
          {0x600000, 6, K::LayerRegs, 1}, {0x700000, 6, K::LayerRegs, 0}, {0x800000, 6, K::LayerRegs, 2},
          {0x900000, 0x80, K::VideoRegs, 0}, {0x900000, 8, K::IrqCause, 0}, {0xA08000, 0x1000, K::Palette, 0},
          {0xB00000, 4, K::OkiA, 0}, {0xB00010, 4, K::OkiB, 0}, {0xB00020, 0x10, K::OkiBank, 0},
          {0xC00000, 2, K::In0, 0}, {0xC00002, 2, K::In1, 0}, {0xD00000, 2, K::EepromW, 0}}},
        {"ddonpach", Id::DoDonPachi, true, false, false, {true, true, false}, 3, {4, 4, 8},
         {false, 256, 0x4000, 256, 0x7F00, 0x7FFF}, 0x8000,
         {{0x000000, 0x100000, K::Rom, 0}, {0x100000, 0x10000, K::Ram, 0}, {0x300000, 4, K::Ymz, 0},
          {0x400000, 0x10000, K::Sprite, 0}, {0x500000, 0x8000, K::Vram, 0}, {0x600000, 0x8000, K::Vram, 1},
          {0x700000, 0x10000, K::Vram, 2}, {0x800000, 0x80, K::VideoRegs, 0}, {0x800000, 8, K::IrqCause, 0},
          {0x900000, 6, K::LayerRegs, 0}, {0xA00000, 6, K::LayerRegs, 1}, {0xB00000, 6, K::LayerRegs, 2},
          {0xC00000, 0x10000, K::Palette, 0}, {0xD00000, 2, K::In0, 0}, {0xD00002, 2, K::In1, 0},
          {0xE00000, 2, K::EepromW, 0}}},
        {"dfeveron", Id::DanguFeveron, true, false, false, {true, true, false}, 2, {4, 4, 4},
         {true, 16, 0x400, 16, 0x3F0, 0x7FF}, 0x800,
         {{0x000000, 0x100000, K::Rom, 0}, {0x100000, 0x10000, K::Ram, 0}, {0x300000, 4, K::Ymz, 0},
          {0x400000, 0x10000, K::Sprite, 0}, {0x500000, 0x8000, K::Vram, 0}, {0x600000, 0x8000, K::Vram, 1},
          {0x708000, 0x1000, K::Palette, 0}, {0x710000, 0x1000, K::Ram, 1}, {0x800000, 0x80, K::VideoRegs, 0},
          {0x800000, 8, K::IrqCause, 0}, {0x900000, 6, K::LayerRegs, 0}, {0xA00000, 6, K::LayerRegs, 1},
          {0xB00000, 2, K::In0, 0}, {0xB00002, 2, K::In1, 0}, {0xC00000, 2, K::EepromW, 0}}},
        {"esprade", Id::EspRade, true, true, true, {true, true, true}, 3, {8, 8, 8},
         {true, 256, 0x4000, 256, 0x7F00, 0x7FFF}, 0x8000,
         {{0x000000, 0x100000, K::Rom, 0}, {0x100000, 0x10000, K::Ram, 0}, {0x300000, 4, K::Ymz, 0},
          {0x400000, 0x10000, K::Sprite, 0}, {0x500000, 0x8000, K::Vram, 0}, {0x600000, 0x8000, K::Vram, 1},
          {0x700000, 0x8000, K::Vram, 2}, {0x800000, 0x80, K::VideoRegs, 0}, {0x800000, 8, K::IrqCause, 0},
          {0x900000, 6, K::LayerRegs, 0}, {0xA00000, 6, K::LayerRegs, 1}, {0xB00000, 6, K::LayerRegs, 2},
          {0xC00000, 0x10000, K::Palette, 0}, {0xD00000, 2, K::In0, 0}, {0xD00002, 2, K::In1, 0},
          {0xE00000, 2, K::EepromW, 0}}},
        {"guwange", Id::Guwange, true, true, false, {true, true, true}, 3, {8, 8, 8},
         {true, 256, 0x4000, 256, 0x7F00, 0x7FFF}, 0x8000,
         {{0x000000, 0x100000, K::Rom, 0}, {0x200000, 0x10000, K::Ram, 0}, {0x300000, 0x80, K::VideoRegs, 0},
          {0x300000, 8, K::IrqCause, 0}, {0x400000, 0x10000, K::Sprite, 0}, {0x500000, 0x8000, K::Vram, 0},
          {0x600000, 0x8000, K::Vram, 1}, {0x700000, 0x8000, K::Vram, 2}, {0x800000, 4, K::Ymz, 0},
          {0x900000, 6, K::LayerRegs, 0}, {0xA00000, 6, K::LayerRegs, 1}, {0xB00000, 6, K::LayerRegs, 2},
          {0xC00000, 0x10000, K::Palette, 0}, {0xD00010, 2, K::In0, 1}, {0xD00010, 2, K::EepromW, 1},
          {0xD00012, 2, K::In1, 1}}},
    };
    return b;
}

constexpr double kRefreshHz = 16000000.0 / 278528.0; // 57.44 Hz: 272 lines of 1024 cycles (measured on a real board)
constexpr s32 kCpuHz = 16000000;
constexpr s32 kCyclesPerFrame = 278528;
constexpr s32 kRenderCycle = 155648;                 // the picture is composed halfway down the visible lines
constexpr s32 kVblankEndCycle = kCpuHz / 1000000 * 2000;
constexpr s32 kAudioSlice = kCyclesPerFrame / 16;    // audio and the sound IRQ advance 16 times per frame
constexpr double kOkiMusicHz = 4220000.0 / 4.0 / 132.0;
constexpr double kOkiFxHz = 4220000.0 / 2.0 / 132.0;

void swap_bytes(std::vector<u8>& v) {
    for (std::size_t i = 0; i + 1 < v.size(); i += 2) std::swap(v[i], v[i + 1]);
}
std::vector<u8> concat(std::initializer_list<const std::vector<u8>*> parts) {
    std::vector<u8> out;
    for (const auto* p : parts) out.insert(out.end(), p->begin(), p->end());
    return out;
}
// ROM_LOAD16_BYTE: a at the even addresses, b at the odd ones
std::vector<u8> interleave_bytes(const std::vector<u8>& a, const std::vector<u8>& b) {
    std::vector<u8> out(a.size() * 2);
    for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) { out[i * 2] = a[i]; out[i * 2 + 1] = b[i]; }
    return out;
}
// ROM_LOAD32_WORD_SWAP: a and b alternate 16-bit words, each with its bytes swapped
void interleave_words32(std::vector<u8>& out, std::size_t base, const std::vector<u8>& a, const std::vector<u8>& b) {
    for (std::size_t i = 0; i + 1 < a.size() && i + 1 < b.size(); i += 2) {
        u8* d = &out[base + i * 2];
        d[0] = a[i + 1]; d[1] = a[i]; d[2] = b[i + 1]; d[3] = b[i];
    }
}

} // namespace

class Cave1Machine final : public MachineInterface {
public:
    Cave1Machine() {
        sprite_ram_.resize(0x8000, 0);
        fb_.resize(Cave1Vdp::kWidth * Cave1Vdp::kHeight, 0);
        audio_.reserve(2048);
        m68k_init(&cpu_);
        bind_cpu();
    }

    ~Cave1Machine() override {
        if (!eeprom_path_.empty()) eeprom_.save_to_file(eeprom_path_);
    }

    bool load_rom(const RomArchive& archive, const std::string& set_name) override {
        board_ = nullptr;
        for (const Board& b : boards()) if (set_name == b.set) board_ = &b;
        if (!board_) return false;

        // By CRC; failing that, by the chip's .uNN extension on the board
        auto find = [&](u32 crc, const char* suffix) -> const std::vector<u8>* {
            if (const RomEntry* e = archive.find_by_crc(crc)) return &e->data;
            const std::size_t n = std::strlen(suffix);
            for (const auto& e : archive.entries()) {
                if (e.name.size() >= n && e.name.compare(e.name.size() - n, n, suffix) == 0) return &e.data;
            }
            return nullptr;
        };
        bool ok = true;
        auto need = [&](u32 crc, const char* suffix) -> const std::vector<u8>& {
            static const std::vector<u8> empty;
            const auto* r = find(crc, suffix);
            if (!r) { ok = false; return empty; }
            return *r;
        };

        std::vector<u8> sprites;
        Cave1Vdp::SpriteFormat sfmt = Cave1Vdp::SpriteFormat::Nibble4Hi;
        std::vector<u8> layer[3], snd_a, snd_b;
        u32 eeprom_crc = 0x315FB546u;
        switch (board_->id) {
            case Id::DonPachi:
                main_rom_ = need(0x89C36802u, ".u29"); swap_bytes(main_rom_);
                sprites = concat({&need(0x7189E953u, ".u44"), &need(0x6984173Fu, ".u45")}); swap_bytes(sprites);
                layer[0] = need(0x6BDA6B66u, ".u54"); layer[1] = need(0x0A0E72B9u, ".u57"); layer[2] = need(0x5DBA06E7u, ".u58");
                snd_a = need(0xD749DE00u, ".u33");
                snd_b = concat({&need(0x0D89FCCAu, ".u32"), &snd_a});
                break;
            case Id::DoDonPachi:
                main_rom_ = interleave_bytes(need(0xB5CDC8D3u, ".u27"), need(0x6BBB063Au, ".u26"));
                sprites = concat({&need(0x14B260ECu, ".u50"), &need(0xE7BA8CCEu, ".u51"), &need(0x02492EE0u, ".u52"),
                                  &need(0xCB4C10F0u, ".u53")});
                swap_bytes(sprites);
                layer[0] = need(0x903096A7u, ".u60"); layer[1] = need(0xD89B7631u, ".u61"); layer[2] = need(0x292BFB6Bu, ".u62");
                snd_a = concat({&need(0x9DFDAFAFu, "u6.bin"), &need(0x795B17D5u, "u7.bin")});
                break;
            case Id::DanguFeveron:
                main_rom_ = interleave_bytes(need(0xBE87F19Du, "u34.bin"), need(0xE53A7DB3u, "u33.bin"));
                sprites = concat({&need(0xA6F6A95Du, "u25.bin"), &need(0x32EDB62Au, "u26.bin")});
                sfmt = Cave1Vdp::SpriteFormat::Nibble4Lo;
                layer[0] = need(0x7A344417u, "u50.bin"); layer[1] = need(0xD21CDDA7u, "u49.bin");
                snd_a = need(0x5F5514DAu, "u19.bin");
                eeprom_crc = 0xC3174959u;
                break;
            case Id::EspRade: {
                main_rom_ = interleave_bytes(need(0x3B510A73u, ".u42"), need(0x97C1B649u, ".u41"));
                sfmt = Cave1Vdp::SpriteFormat::Pixel8;
                const auto &s63 = need(0x2F2FE92Cu, ".u63"), &s64 = need(0x491A3DA4u, ".u64"),
                           &s65 = need(0x06563EFEu, ".u65"), &s66 = need(0x7BBE4CFCu, ".u66");
                if (ok) {
                    sprites.assign(0x1000000, 0);
                    interleave_words32(sprites, 0, s63, s64);
                    interleave_words32(sprites, 0x800000, s65, s66);
                }
                layer[0] = concat({&need(0xE7CA6936u, ".u54"), &need(0xF53BD94Fu, ".u55")});
                layer[1] = concat({&need(0xE7ABE7B4u, ".u52"), &need(0x51A0F391u, ".u53")});
                layer[2] = need(0x0B9B875Cu, ".u51");
                snd_a = need(0xF54B1CABu, ".u19");
                break;
            }
            case Id::Guwange: {
                main_rom_ = interleave_bytes(need(0xF86B5293u, "u0127.bin"), need(0x6C0E3B93u, "u0129.bin"));
                sfmt = Cave1Vdp::SpriteFormat::Pixel8;
                const auto &s83 = need(0xADC4B9C4u, "u083.bin"), &s82 = need(0x3D75876Cu, "u082.bin"),
                           &s86 = need(0x188E4F81u, "u086.bin"), &s85 = need(0xA7D5659Eu, "u085.bin");
                if (ok) {
                    sprites.assign(0x2000000, 0);
                    interleave_words32(sprites, 0, s83, s82);
                    interleave_words32(sprites, 0x1000000, s86, s85);
                    interleave_words32(sprites, 0x1800000, s86, s85); // ROM_RELOAD
                }
                layer[0] = need(0x0369491Fu, "u101.bin"); layer[1] = need(0xE28D6855u, "u10102.bin");
                layer[2] = need(0x0FE91B8Eu, "u10103.bin");
                snd_a = need(0xB3D75691u, "u0462.bin");
                eeprom_crc = 0xC3174959u;
                break;
            }
        }
        if (!ok || main_rom_.size() < 8) return false;

        main_rom_.resize(0x100000, 0); // the board decodes 1 MB
        const std::size_t rom_span = (board_->id == Id::DonPachi) ? 0x80000 : 0x100000;
        main_rom_.resize(rom_span, 0);

        main_ram_.assign(0x10000, 0);
        extra_ram_.assign(0x1000, 0);
        palette_.assign(board_->palette_entries, 0);
        for (int i = 0; i < 3; ++i) {
            const std::size_t words = !board_->layer_full[i] ? 0x2000 : 0x4000;
            vram_[i].assign(i < board_->layers ? words : 0, 0);
        }
        vdp_.configure(board_->vdp);
        vdp_.set_sprites(std::move(sprites), sfmt);
        for (int i = 0; i < board_->layers; ++i) vdp_.set_tiles(i, std::move(layer[i]), board_->layer_bpp[i]);

        if (board_->ymz) {
            snd_rom_[0] = std::move(snd_a);
            ymz_.init(snd_rom_[0].data(), snd_rom_[0].size());
        } else {
            snd_rom_[0] = std::move(snd_a);
            snd_rom_[1] = std::move(snd_b);
            oki_[0].init(snd_rom_[0].data(), snd_rom_[0].size(), kOkiMusicHz, false);
            oki_[1].init(snd_rom_[1].data(), snd_rom_[1].size(), kOkiFxHz, true);
        }

        eeprom_.clear_memory();
        const std::vector<u8>* ee = find(eeprom_crc, "eeprom");
        if (!ee) { // the name varies between sets: any 128-byte "eeprom" file
            for (const auto& e : archive.entries()) if (e.data.size() == 128 && e.name.find("eeprom") != std::string::npos) ee = &e.data;
        }
        if (ee && ee->size() >= 128) {
            for (std::size_t i = 0; i < SerialEeprom93C46::kWords; ++i) {
                eeprom_.set_word(i, static_cast<u16>(((*ee)[i * 2] << 8) | (*ee)[i * 2 + 1]));
            }
        }
#ifdef CAVEORBIS_PLATFORM_PS4
        eeprom_path_ = "/data/caveorbis/saves/" + set_name + ".eeprom";
        eeprom_.load_from_file(eeprom_path_);
#endif
        reset();
        return true;
    }

    void reset() override {
        std::fill(main_ram_.begin(), main_ram_.end(), u8{0});
        std::fill(extra_ram_.begin(), extra_ram_.end(), u8{0});
        for (auto* v : {&sprite_ram_, &palette_, &vram_[0], &vram_[1], &vram_[2]}) std::fill(v->begin(), v->end(), u16{0});
        io_ = IoState{};
        io_.ymz_phase = 1.0;
        io_.unknown_irq = board_ && board_->unknown_irq_at_reset;
        eeprom_.reset();
        oki_[0].reset();
        oki_[1].reset();
        ymz_.reset();
        audio_.clear();
        m68k_pulse_reset(&cpu_);
        update_irq();
    }

    void run_frame(u16 input_p1, u16 input_p2, const MachineConfig& cfg) override {
        if (!board_) return;
        p1_ = input_p1;
        p2_ = input_p2;
        audio_.clear();
        frame_pos_ = io_.cycle_debt;
        io_.audio_pos = io_.cycle_debt;

        // Start of vblank: IRQ 1 and the sprite list is copied into the 013 chip's buffer
        io_.vblank_irq = true;
        io_.in_vblank = true;
        update_irq();
        vdp_.latch_sprites(sprite_ram_.data(), sprite_ram_.size(), io_.video_regs);

        run_until(kRenderCycle);
        if (!cfg.headless) render();
        run_until(kVblankEndCycle);
        io_.in_vblank = false;
        io_.frame_toggle ^= 1;
        run_until(kCyclesPerFrame);
        io_.cycle_debt = frame_pos_ - kCyclesPerFrame;
        sync_audio(frame_pos_);
    }

    // Delivers the audio of the last emulated frame resampled to num_frames samples (the output video sets the
    // pace: at 60 Hz that is 800 samples per frame instead of the ~835 native ones).
    void generate_audio(s16* out, std::size_t num_frames) override {
        if (!out || num_frames == 0) return;
        const std::size_t n = audio_.size();
        for (std::size_t i = 0; i < num_frames; ++i) {
            s16 s = 0;
            if (n > 0) {
                const double pos = static_cast<double>(i + 1) * static_cast<double>(n) / static_cast<double>(num_frames) - 1.0;
                const double p = std::max(pos, -1.0);
                const auto k = static_cast<std::ptrdiff_t>(p + 1.0) - 1;
                const double a = (k < 0) ? last_sample_ : audio_[static_cast<std::size_t>(k)];
                const double b = audio_[std::min(n - 1, static_cast<std::size_t>(k + 1))];
                s = static_cast<s16>(a + (b - a) * (p - static_cast<double>(k)));
            }
            out[i * 2] = out[i * 2 + 1] = s;
        }
        last_sample_ = n ? audio_.back() : s16{0};
        audio_.clear();
    }

    bool can_skip_drawing() const override { return true; }
    void flush_saves() override { if (!eeprom_path_.empty()) eeprom_.save_to_file(eeprom_path_); }
    const u16* framebuffer_rgb555() const override { return fb_.data(); }
    u32 width() const override { return Cave1Vdp::kWidth; }
    u32 height() const override { return Cave1Vdp::kHeight; }
    double native_refresh_hz() const override { return kRefreshHz; }
    Orientation default_orientation() const override { return Orientation::TateCCW; }

    std::size_t state_size() const override {
        std::size_t n = 0;
        visit(*this, [&](const void*, std::size_t sz) { n += sz; });
        return n;
    }

    bool serialize_state(std::vector<u8>& out) const override {
        out.resize(state_size());
        u8* p = out.data();
        visit(*this, [&](const void* d, std::size_t sz) { std::memcpy(p, d, sz); p += sz; });
        return true;
    }

    bool deserialize_state(const std::vector<u8>& in) override {
        if (in.size() != state_size()) return false;
        const u8* p = in.data();
        visit(*this, [&](void* d, std::size_t sz) { std::memcpy(d, p, sz); p += sz; });
        bind_cpu();
        update_irq();
        return true;
    }

private:
    struct IoState {
        u16 video_regs[0x40]{};
        u16 layer_regs[3][3]{};
        s32 cycle_debt = 0;
        s32 audio_pos = 0;
        double ymz_phase = 1.0;
        s32 ymz_prev = 0, ymz_cur = 0;
        bool vblank_irq = false, unknown_irq = false, in_vblank = false;
        u8 frame_toggle = 0;
    };

    template <typename Self, typename Fn>
    static void visit(Self& m, Fn&& fn) {
        static_assert(std::is_trivially_copyable_v<SerialEeprom93C46>);
        static_assert(std::is_trivially_copyable_v<Ymz280b::State>);
        fn(&m.cpu_, sizeof(m.cpu_));
        fn(&m.io_, sizeof(m.io_));
        fn(&m.eeprom_, sizeof(m.eeprom_));
        fn(&m.ymz_.state(), sizeof(Ymz280b::State));
        fn(&m.oki_[0].state(), sizeof(OkiM6295::State));
        fn(&m.oki_[1].state(), sizeof(OkiM6295::State));
        fn(m.main_ram_.data(), m.main_ram_.size());
        fn(m.extra_ram_.data(), m.extra_ram_.size());
        fn(m.sprite_ram_.data(), m.sprite_ram_.size() * 2);
        fn(m.palette_.data(), m.palette_.size() * 2);
        for (auto& v : m.vram_) fn(v.data(), v.size() * 2);
    }

    void bind_cpu() {
        cpu_.ctx = this;
        cpu_.read8 = &Cave1Machine::s_read8;
        cpu_.read16 = &Cave1Machine::s_read16;
        cpu_.read32 = &Cave1Machine::s_read32;
        cpu_.write8 = &Cave1Machine::s_write8;
        cpu_.write16 = &Cave1Machine::s_write16;
        cpu_.write32 = &Cave1Machine::s_write32;
    }

    // IRQ 1 is the OR of vblank, sound and ESP Ra.De.'s "unknown" IRQ
    void update_irq() {
        const bool on = io_.vblank_irq || io_.unknown_irq || (board_ && board_->ymz && ymz_.irq());
        m68k_set_irq_line(&cpu_, on ? 1 : 0);
    }

    void run_until(s32 target) {
        while (target > frame_pos_) {
            const s32 slice_end = std::min(target, (frame_pos_ / kAudioSlice + 1) * kAudioSlice);
            frame_pos_ += m68k_execute(&cpu_, slice_end - frame_pos_);
            sync_audio(frame_pos_);
            update_irq();
        }
    }

    void render() {
        Cave1Vdp::Layer l[3];
        for (int i = 0; i < board_->layers; ++i) {
            if (board_->layer_full[i]) {
                l[i].tiles16 = vram_[i].data();
                l[i].lineram = vram_[i].data() + 0x800;
                l[i].tiles8 = vram_[i].data() + 0x2000;
            } else {
                l[i].tiles8 = vram_[i].data();
            }
            l[i].regs = io_.layer_regs[i];
        }
        vdp_.render(l, io_.video_regs, palette_.data(), fb_.data());
    }

    // Generates audio up to the given cycle of the frame, so each command sounds at its exact moment
    void sync_audio(s32 cycle) {
        if (!board_) return;
        const auto want = static_cast<std::size_t>(std::max<s64>(0, static_cast<s64>(cycle) * 48000 / kCpuHz));
        while (audio_.size() < want && audio_.size() < audio_.capacity()) {
            s32 mix;
            if (board_->ymz) {
                io_.ymz_phase += Ymz280b::kNativeRate / 48000.0;
                while (io_.ymz_phase >= 1.0) {
                    io_.ymz_phase -= 1.0;
                    s32 l, r;
                    ymz_.next_sample(l, r);
                    io_.ymz_prev = io_.ymz_cur;
                    io_.ymz_cur = l + r;
                }
                mix = io_.ymz_prev + static_cast<s32>(static_cast<double>(io_.ymz_cur - io_.ymz_prev) * io_.ymz_phase);
            } else {
                const s32 a = oki_[0].next_sample_48k() * 8 / 5; // music at 1.6x
                const s32 b = oki_[1].next_sample_48k();
                mix = (a + b) * 6;
            }
            audio_.push_back(static_cast<s16>(std::clamp(mix, -32768, 32767)));
        }
        update_irq();
    }
    void sync_audio_now() { sync_audio(frame_pos_ + m68k_cycles_into_slice(&cpu_)); }

    // ---- Bus ----

    // Frontend inputs (active low): bit 7 = coin, bit 8 = start
    static u16 cave_in0(u16 in) {
        return static_cast<u16>((in & 0x007F) | ((in >> 1) & 0x0080) | ((in & 0x0080) << 1) | 0xFE00);
    }
    u16 read_in0() const {
        if (board_->id != Id::Guwange) return cave_in0(p1_);
        // Guwange: both players in one word; start 1 in bit 0, directions and buttons in bits 1-7
        auto player = [](u16 in) { return static_cast<u16>((in & 0x7F) << 1); };
        return static_cast<u16>(player(p1_) | ((p1_ >> 8) & 1) | (player(p2_) << 8) | (((p2_ >> 8) & 1) << 8));
    }
    u16 read_in1() const {
        const bool do_bit = eeprom_.read_do();
        if (board_->id == Id::Guwange) {
            u16 v = 0xFF7F;
            v = static_cast<u16>((v & ~0x0001) | (p1_ & 0x80 ? 1 : 0));
            v = static_cast<u16>((v & ~0x0002) | (p2_ & 0x80 ? 2 : 0));
            return static_cast<u16>(do_bit ? (v | 0x0080) : (v & ~0x0080));
        }
        return static_cast<u16>((cave_in0(p2_) & ~0x0800) | (do_bit ? 0x0800 : 0));
    }

    u16 irq_cause(u32 o) {
        if (board_->irq013) { // 013-chip board format: all ones except the active bits
            u16 r = 0xFFFF;
            if (o < 2) {
                if (io_.vblank_irq) r &= ~0x01;
                if (io_.unknown_irq) r &= ~0x02;
                if (io_.in_vblank) r &= ~0x04;
                if (!io_.frame_toggle) r &= ~0x08;
            }
            if (o == 4) io_.vblank_irq = false;
            if (o == 6) io_.unknown_irq = false;
            update_irq();
            return r;
        }
        u16 r = 0x0003;
        if (io_.vblank_irq) r ^= 0x01;
        if (io_.unknown_irq) r ^= 0x02;
        if (o == 4) io_.vblank_irq = false;
        if (o == 6) io_.unknown_irq = false;
        if (o == 0) { r &= ~4; r |= io_.in_vblank ? 0 : 4; }
        update_irq();
        return r;
    }

    u16 vram_word(const std::vector<u16>& v, u32 o) const { return v[(o >> 1) & (v.size() - 1)]; }

    u16 read_word(u32 a) {
        for (const Region& r : board_->map) {
            const u32 o = a - r.base;
            if (o >= r.size) continue;
            switch (r.kind) {
                case Kind::Rom: return static_cast<u16>((main_rom_[a] << 8) | main_rom_[a + 1]);
                case Kind::Ram: {
                    const auto& m = r.arg ? extra_ram_ : main_ram_;
                    return static_cast<u16>((m[o] << 8) | m[o + 1]);
                }
                case Kind::Sprite: return sprite_ram_[o >> 1];
                case Kind::Vram: return vram_word(vram_[r.arg], o);
                case Kind::LayerRegs: return io_.layer_regs[r.arg][o >> 1];
                case Kind::IrqCause: return irq_cause(o);
                case Kind::Palette: return palette_[(o >> 1) & (palette_.size() - 1)];
                case Kind::OkiA: sync_audio_now(); return oki_[0].read_status();
                case Kind::OkiB: sync_audio_now(); return oki_[1].read_status();
                case Kind::Ymz: {
                    sync_audio_now();
                    const u16 v = ymz_.read(o >> 1);
                    update_irq();
                    return v;
                }
                case Kind::In0: return read_in0();
                case Kind::In1: return read_in1();
                default: continue; // write-only regions
            }
        }
        return 0;
    }

    // mask: 0xFFFF word, 0xFF00 even byte, 0x00FF odd byte
    void write_word(u32 a, u16 v, u16 mask) {
        for (const Region& r : board_->map) {
            const u32 o = a - r.base;
            if (o >= r.size) continue;
            auto put = [&](u16& d) { d = static_cast<u16>((d & ~mask) | (v & mask)); };
            switch (r.kind) {
                case Kind::Ram: {
                    auto& m = r.arg ? extra_ram_ : main_ram_;
                    if (mask & 0xFF00) m[o] = static_cast<u8>(v >> 8);
                    if (mask & 0x00FF) m[o + 1] = static_cast<u8>(v);
                    return;
                }
                case Kind::Sprite: put(sprite_ram_[o >> 1]); return;
                case Kind::Vram: {
                    auto& m = vram_[r.arg];
                    put(m[(o >> 1) & (m.size() - 1)]);
                    return;
                }
                case Kind::LayerRegs: put(io_.layer_regs[r.arg][o >> 1]); return;
                case Kind::VideoRegs: put(io_.video_regs[o >> 1]); return;
                case Kind::Palette: put(palette_[(o >> 1) & (palette_.size() - 1)]); return;
                case Kind::OkiA: if (mask & 0xFF) { sync_audio_now(); oki_[0].write(static_cast<u8>(v)); } return;
                case Kind::OkiB: if (mask & 0xFF) { sync_audio_now(); oki_[1].write(static_cast<u8>(v)); } return;
                case Kind::OkiBank:
                    if (mask & 0xFF) { sync_audio_now(); oki_[(o >> 3) & 1].set_bank((o >> 1) & 3, static_cast<u8>(v)); }
                    return;
                case Kind::Ymz:
                    if (mask & 0xFF) { sync_audio_now(); ymz_.write(o >> 1, static_cast<u8>(v)); update_irq(); }
                    return;
                case Kind::EepromW:
                    if (r.arg == 0 && (mask & 0xFF00)) {
                        eeprom_.write_lines((v >> 9) & 1, (v >> 10) & 1, (v >> 11) & 1);
                    } else if (r.arg == 1 && (mask & 0x00FF)) { // Guwange: data bit 7, clock bit 6, select bit 5
                        eeprom_.write_lines((v >> 5) & 1, (v >> 6) & 1, (v >> 7) & 1);
                    }
                    return;
                default: continue; // read-only regions
            }
        }
    }

    static Cave1Machine& self(void* ctx) { return *static_cast<Cave1Machine*>(ctx); }
    static u16 s_read16(void* ctx, u32 a) { return self(ctx).read_word(a & 0xFFFFFEu); }
    static u8 s_read8(void* ctx, u32 a) {
        const u16 w = self(ctx).read_word(a & 0xFFFFFEu);
        return static_cast<u8>((a & 1) ? w : (w >> 8));
    }
    static u32 s_read32(void* ctx, u32 a) {
        const u32 hi = s_read16(ctx, a);
        return (hi << 16) | s_read16(ctx, a + 2);
    }
    static void s_write16(void* ctx, u32 a, u16 v) { self(ctx).write_word(a & 0xFFFFFEu, v, 0xFFFF); }
    static void s_write8(void* ctx, u32 a, u8 v) {
        self(ctx).write_word(a & 0xFFFFFEu, static_cast<u16>(v * 0x0101u), (a & 1) ? 0x00FF : 0xFF00);
    }
    static void s_write32(void* ctx, u32 a, u32 v) {
        s_write16(ctx, a, static_cast<u16>(v >> 16));
        s_write16(ctx, a + 2, static_cast<u16>(v));
    }

    const Board* board_ = nullptr;
    m68k_state_t cpu_{};
    Cave1Vdp vdp_{};
    OkiM6295 oki_[2]{};
    Ymz280b ymz_{};
    SerialEeprom93C46 eeprom_{};
    std::string eeprom_path_;
    IoState io_{};
    s32 frame_pos_ = 0;
    u16 p1_ = 0xFFFF;
    u16 p2_ = 0xFFFF;

    std::vector<u8> main_rom_, snd_rom_[2], main_ram_, extra_ram_;
    std::vector<u16> sprite_ram_, palette_, vram_[3], fb_;
    std::vector<s16> audio_; // mono 48 kHz of the frame being run
    s16 last_sample_ = 0;
};

std::unique_ptr<MachineInterface> create_cave1_machine() {
    return std::make_unique<Cave1Machine>();
}

} // namespace cave
