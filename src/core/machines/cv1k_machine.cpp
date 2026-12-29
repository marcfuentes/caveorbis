// CAVE CV1000-B / CV1000-D (SH-3 + blitter FPGA + YMZ770C). The board itself is spelunkomp's (GPL-3.0-only, see
// third_party/spelunkomp and THIRD_PARTY_NOTICES.md); this file only adapts it to MachineInterface: it finds the
// set's files, feeds the inputs, runs a frame and hands back the picture and the audio.
#include "machine_interface.hpp"
#include "../video/cv1k_raster.hpp"

// Third-party headers: not written to our warning policy
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wshadow"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#endif
#include "spelunkomp/machine/cv1000.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace cave {

namespace {

constexpr std::size_t kScreenW = spelunk::Blitter::kScreenWidth;
constexpr std::size_t kScreenH = spelunk::Blitter::kScreenHeight;

void swap_words(std::vector<u8>& v) {
    for (std::size_t i = 0; i + 1 < v.size(); i += 2) std::swap(v[i], v[i + 1]);
}

std::string stem_of(const std::string& name) {
    std::size_t b = name.find_last_of("/\\");
    std::string st = (b == std::string::npos) ? name : name.substr(b + 1);
    const std::size_t dot = st.find('.');
    if (dot != std::string::npos) st.resize(dot);
    for (char& ch : st) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return st;
}

bool ends_with(const std::string& s, const char* suffix) {
    const std::size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// Some flash dumps carry 0x100 extra bytes after the chip's contents: the contents are the first `base` bytes.
// Returns the chip's size if `size` is a valid dump size for it (exactly, or with the extra bytes), else 0.
std::size_t chip_size(std::size_t size, std::size_t a, std::size_t b = 0) {
    for (std::size_t base : {a, b}) {
        if (base && (size == base || size == base + 0x100)) return base;
    }
    return 0;
}

// Frontend inputs (active low): bit 0-3 directions, 4-6 buttons, 7 coin, 8 start
std::uint32_t player_bits(u16 in) {
    return static_cast<std::uint32_t>(~in) & 0x7Fu; // up, down, left, right, buttons 1-3
}

} // namespace

class Cv1kMachine final : public MachineInterface {
public:
    static constexpr double kRefreshHz = 102400000.0 / (262.0 * 407.0 * 16.0); // 60.0184 Hz

    Cv1kMachine() : fb_(kScreenW * kScreenH, 0) { audio_.reserve(4096); }

    ~Cv1kMachine() override { save_eeprom(); }

    bool load_rom(const RomArchive& archive, const std::string& set_name) override {
        yoko_ = (set_name == "deathsml" || set_name == "dsmbl" || set_name == "akatana");

        // Classify by size and exact stem: u4 (program flash), u2 (NAND), u23 + u24 (sound ROMs)
        const RomEntry *prog = nullptr, *nand = nullptr, *snd_lo = nullptr, *snd_hi = nullptr;
        for (const auto& e : archive.entries()) {
            const std::string st = stem_of(e.name);
            if (e.data.size() == spelunk::Nand::kSize) nand = &e;
            else if (ends_with(st, "u4") && chip_size(e.data.size(), 0x200000, 0x400000)) prog = &e;
            else if (ends_with(st, "u23") && chip_size(e.data.size(), 0x400000)) snd_lo = &e;
            else if (ends_with(st, "u24") && chip_size(e.data.size(), 0x400000)) snd_hi = &e;
        }
        if (!prog || !nand || !snd_lo || !snd_hi) return false;

        raster_.reset(); // (it draws into the board's VRAM)
        board_ = std::make_unique<spelunk::Cv1000>();
        const std::size_t prog_size = chip_size(prog->data.size(), 0x200000, 0x400000);
        board_->boardD = prog_size == 0x400000;
        {
            std::vector<u8> p = archive.take_data(prog);
            p.resize(prog_size);
            swap_words(p);
            for (std::size_t at = 0; at < board_->program.size(); at += p.size()) {
                std::memcpy(&board_->program[at], p.data(), p.size());
            }
        }
        board_->nand.data = archive.take_data(nand);
        for (const RomEntry* e : {snd_lo, snd_hi}) {
            std::vector<u8> s = archive.take_data(e);
            s.resize(0x400000);
            swap_words(s);
            std::memcpy(&board_->soundRom[e == snd_lo ? 0 : 0x400000], s.data(), s.size());
        }
        board_->Reset();
#ifdef CAVEORBIS_PLATFORM_PS4
        eeprom_path_ = "/data/caveorbis/saves/" + set_name + ".eeprom";
        load_eeprom();
#endif
        apply_slowdown(SlowdownMode::AuthenticHardware, true);
        raster_ = std::make_unique<Cv1kRaster>(board_->blitter.vram.data());
        return true;
    }

    void flush_saves() override { save_eeprom(); }

    void reset() override {
        if (!board_) return;
        raster_->sync();
        board_->Reset();
        audio_.clear();
    }

    void run_frame(u16 input_p1, u16 input_p2, const MachineConfig& cfg) override {
        if (!board_) return;
        apply_slowdown(cfg.slowdown, false);
        board_->inputs[0] = player_bits(input_p1);
        board_->inputs[1] = player_bits(input_p2);
        std::uint32_t sys = 0;
        if (!(input_p1 & 0x80)) sys |= spelunk::kSysCoin1;
        if (!(input_p1 & 0x100)) sys |= spelunk::kSysStart1;
        if (!(input_p2 & 0x80)) sys |= spelunk::kSysCoin2;
        if (!(input_p2 & 0x100)) sys |= spelunk::kSysStart2;
        board_->system = sys;

        // The draw lists are run and timed here, and their pixels drawn on the raster's thread. Speculative (run-ahead)
        // frames and benchmarks draw none
        board_->blitter.rasterize = false;
        board_->blitter.native = cfg.headless ? nullptr : raster_->begin_frame();
        board_->RunFrame();
        if (!cfg.headless) raster_->submit_frame();

        auto& out = board_->sound.out;
        audio_.assign(out.begin(), out.end()); // capacity is reserved: no allocation once warm
        out.clear();

        if (cfg.headless) return;
        // (the picture as Blitter::Picture finds it; VRAM's pixels are RGB555 already, under the transparency bit)
        const u32 sx = board_->blitter.ShownX(), sy = board_->blitter.ShownY();
        raster_->wait_for_window(sx, sy);
        constexpr u32 kVramW = spelunk::Blitter::kVramWidth, kVramH = spelunk::Blitter::kVramHeight;
        const u16* vram = board_->blitter.vram.data();
        u16* fb = fb_.data();
        for (u32 y = 0; y < kScreenH; ++y) {
            const u16* row = vram + static_cast<std::size_t>((sy + y) & (kVramH - 1)) * kVramW;
            for (u32 x = 0; x < kScreenW; ++x) *fb++ = row[(sx + x) & (kVramW - 1)] & 0x7FFF;
        }
    }

    // The chip makes one channel at its own rate (16-32 kHz); stretch the frame's samples over num_frames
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
        if (n) last_sample_ = audio_.back();
    }

    const u16* framebuffer_rgb555() const override { return fb_.data(); }
    u32 width() const override { return static_cast<u32>(kScreenW); }
    u32 height() const override { return static_cast<u32>(kScreenH); }
    double native_refresh_hz() const override { return kRefreshHz; }
    Orientation default_orientation() const override { return yoko_ ? Orientation::Yoko : Orientation::TateCCW; }

    // A whole board state is large (main RAM + 64 MB of VRAM); its size varies with the NAND blocks written
    std::size_t state_size() const override {
        if (!board_) return 0;
        std::vector<u8> tmp; // (a whole state is made to know: some 80 MB, more while it grows. Not for a console to call)
        serialize_state(tmp);
        return tmp.size();
    }

    bool serialize_state(std::vector<u8>& out) const override {
        if (!board_) return false;
        raster_->sync();
        out.clear();
        out.reserve(96u << 20); // (grown by doubling it would hold twice as much for a moment)
        spelunk::Archive ar(out, true);
        board_->Serialize(ar);
        return true;
    }

    bool deserialize_state(const std::vector<u8>& in) override {
        if (!board_) return false;
        raster_->sync();
        std::vector<u8>& data = const_cast<std::vector<u8>&>(in); // read only
        spelunk::Archive ar(data, false);
        board_->Serialize(ar);
        return ar.Ok();
    }

private:
    // 0: as the board (full model), 1: off, 2: light (spelunkomp's own choices)
    void apply_slowdown(SlowdownMode mode, bool force) {
        if (!force && mode == applied_) return;
        applied_ = mode;
        const bool on = mode != SlowdownMode::None;
        const bool lite = mode == SlowdownMode::Reduced;
        spelunk::Sh3Timing::liteFast = false;
        if (on && (!board_->cpu.timing || board_->cpu.lite)) board_->cpu.timingPaths.Forget();
        board_->cpu.timing = on;
        // Native mode (with no translations built, so it still interprets, by blocks) is what turns on spelunkomp's skipping
        // of the games' wait loops: those are most of a busy frame, and skipping them gives the same cycles and state
        // the turns would. Interrupts are taken at block ends: a few cycles of difference
        board_->cpu.mode = spelunk::SH3::Mode::Native;
        board_->cpu.lite = on && lite;
        board_->cpu.fastBlocks = std::getenv("CAVEORBIS_NO_FAST_BLOCKS") == nullptr; // (to compare with the interpreter)
    }

#ifdef CAVEORBIS_PLATFORM_PS4
    void load_eeprom() {
        if (FILE* f = std::fopen(eeprom_path_.c_str(), "rb")) {
            std::fread(board_->rtc.eeprom.data(), sizeof(std::uint16_t), board_->rtc.eeprom.size(), f);
            std::fclose(f);
        }
    }
#endif
    void save_eeprom() {
#ifdef CAVEORBIS_PLATFORM_PS4
        if (board_ && !eeprom_path_.empty() && board_->rtc.eepromChanged) {
            if (FILE* f = std::fopen(eeprom_path_.c_str(), "wb")) {
                std::fwrite(board_->rtc.eeprom.data(), sizeof(std::uint16_t), board_->rtc.eeprom.size(), f);
                std::fclose(f);
            }
        }
#endif
    }

    std::unique_ptr<spelunk::Cv1000> board_;
    std::unique_ptr<Cv1kRaster> raster_; // after board_: it stops before the VRAM it draws into goes
    std::vector<u16> fb_;
    std::vector<s16> audio_;
    s16 last_sample_ = 0;
    bool yoko_ = false;
    SlowdownMode applied_ = SlowdownMode::AuthenticHardware;
    std::string eeprom_path_;
};

std::unique_ptr<MachineInterface> create_cv1k_machine() {
    return std::make_unique<Cv1kMachine>();
}

} // namespace cave
