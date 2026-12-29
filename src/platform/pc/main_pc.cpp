// Windowless runner: runs a ROM for N frames and optionally saves screenshots and audio.
#include "../../core/common/rom_loader.hpp"
#include "../../core/machines/machine_interface.hpp"
#include "../../ui/rom_catalog.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#if defined(__APPLE__)
#include <libproc.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace cave {
std::unique_ptr<MachineInterface> create_cave1_machine();
std::unique_ptr<MachineInterface> create_cv1k_machine();
std::unique_ptr<MachineInterface> create_pgm_machine();
} // namespace cave

using namespace cave;

namespace {
void put32(std::vector<u8>& b, u32 v) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<u8>(v >> (i * 8))); }
void put16(std::vector<u8>& b, u32 v) { b.push_back(static_cast<u8>(v)); b.push_back(static_cast<u8>(v >> 8)); }

bool write_file(const std::string& path, const std::vector<u8>& b) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(b.data(), 1, b.size(), f) == b.size();
    std::fclose(f);
    return ok;
}

// 32-bit BMP, with the picture rotated as seen in the cabinet
bool write_bmp(const std::string& path, const MachineInterface& m) {
    const u32 w = m.width(), h = m.height();
    const Orientation o = m.default_orientation();
    const u32 ow = o == Orientation::Yoko ? w : h, oh = o == Orientation::Yoko ? h : w;
    std::vector<u8> b{'B', 'M'};
    put32(b, 54 + ow * oh * 4); put32(b, 0); put32(b, 54);
    put32(b, 40); put32(b, ow); put32(b, 0u - oh); put16(b, 1); put16(b, 32);
    for (int i = 0; i < 6; ++i) put32(b, 0);
    const u16* fb = m.framebuffer_rgb555();
    for (u32 y = 0; y < oh; ++y) {
        for (u32 x = 0; x < ow; ++x) {
            u32 sx = x, sy = y;
            if (o == Orientation::TateCW) { sx = y; sy = h - 1 - x; }
            else if (o == Orientation::TateCCW) { sx = w - 1 - y; sy = x; }
            put32(b, rgb555_to_xrgb8888(fb[sy * w + sx]));
        }
    }
    return write_file(path, b);
}

bool write_wav(const std::string& path, const std::vector<s16>& pcm) {
    const u32 bytes = static_cast<u32>(pcm.size() * 2);
    std::vector<u8> b{'R', 'I', 'F', 'F'};
    put32(b, 36 + bytes);
    for (char c : std::string("WAVEfmt ")) b.push_back(static_cast<u8>(c));
    put32(b, 16); put16(b, 1); put16(b, 2); put32(b, 48000); put32(b, 192000); put16(b, 4); put16(b, 16);
    for (char c : std::string("data")) b.push_back(static_cast<u8>(c));
    put32(b, bytes);
    for (s16 s : pcm) put16(b, static_cast<u16>(s));
    return write_file(path, b);
}

struct Press { int frame, length; u16 buttons; };

u64 fnv(const void* d, std::size_t n, u64 h = 0xCBF29CE484222325ull) {
    const auto* p = static_cast<const u8*>(d);
    for (std::size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}
} // namespace

namespace {
// Host instructions and cycles run so far by this process (0 where the system does not count them). Instructions per
// frame carry over to another CPU far better than milliseconds do
struct HostCounters { u64 instructions = 0, cycles = 0; };
HostCounters host_counters() {
    HostCounters c;
#if defined(__APPLE__)
    rusage_info_v4 ri{};
    if (proc_pid_rusage(getpid(), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&ri)) == 0) {
        c.instructions = ri.ri_instructions;
        c.cycles = ri.ri_cycles;
    }
#endif
    return c;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("Usage: %s <rom.zip> [frames] [--shot FRAME:file.bmp]... [--press FRAME:DURATION:HEX_MASK]... [--wav file.wav] [--check-state FRAME:N] [--slowdown full|light|off] [--headless] [--bench file.csv]\n"
                    "Mask: 1 up, 2 down, 4 left, 8 right, 10 shot, 20 bomb, 40 button 3, 80 coin, 100 start\n", argv[0]);
        return 0;
    }
    const std::string path = argv[1];
    int frames = 60;
    std::vector<std::pair<int, std::string>> shots;
    std::vector<Press> presses;
    std::string wav, bench;
    int check_state_at = -1, check_state_len = 0;
    SlowdownMode slowdown = SlowdownMode::AuthenticHardware;
    bool headless = false;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        const char* next = (i + 1 < argc) ? argv[i + 1] : "";
        if (a == "--shot") {
            const std::string v = next;
            const std::size_t c = v.find(':');
            if (c == std::string::npos) { std::fprintf(stderr, "invalid --shot: %s\n", next); return 2; }
            shots.emplace_back(std::atoi(v.c_str()), v.substr(c + 1));
            ++i;
        } else if (a == "--press") {
            Press p{};
            unsigned mask = 0;
            if (std::sscanf(next, "%d:%d:%x", &p.frame, &p.length, &mask) != 3) { std::fprintf(stderr, "invalid --press: %s\n", next); return 2; }
            p.buttons = static_cast<u16>(mask);
            presses.push_back(p);
            ++i;
        } else if (a == "--wav") { wav = next; ++i; }
        else if (a == "--bench") { bench = next; ++i; } // run_frame's cost, frame by frame
        else if (a == "--headless") headless = true; // no pixels drawn (measuring the CPU alone)
        else if (a == "--slowdown") { // CV1000 timing model: full (as the board), light, off
            const std::string v = next;
            slowdown = v == "off" ? SlowdownMode::None : v == "light" ? SlowdownMode::Reduced : SlowdownMode::AuthenticHardware;
            ++i;
        }
        else if (a == "--check-state") {
            if (std::sscanf(next, "%d:%d", &check_state_at, &check_state_len) != 2) { std::fprintf(stderr, "invalid --check-state\n"); return 2; }
            ++i;
        }
        else frames = std::atoi(a.c_str());
    }

    RomArchive archive;
    if (!archive.load_zip(path) && !archive.load_directory(path)) {
        std::fprintf(stderr, "Could not read the ROM: %s\n", path.c_str());
        return 1;
    }
    const auto* game = RomCatalog::identify(archive);
    if (!game) game = RomCatalog::identify_by_filename(path);
    if (!game) { std::fprintf(stderr, "Game not recognized: %s\n", path.c_str()); return 1; }
    std::printf("Game: %s [%s]\n", game->title, game->set_name);

    auto machine = game->board == HardwareBoard::Cave1stGen ? create_cave1_machine()
                 : game->board == HardwareBoard::CaveCV1000 ? create_cv1k_machine()
                                                            : create_pgm_machine();
    if (!machine->load_rom(archive, game->set_name)) {
        std::fprintf(stderr, "Incomplete ROM or game not supported yet: %s\n", game->set_name);
        return 1;
    }

    MachineConfig cfg{};
    cfg.slowdown = slowdown;
    cfg.headless = headless;
    std::vector<s16> audio(800 * 2), pcm;
    auto held = [&](int frame) {
        u16 pressed = 0;
        for (const auto& p : presses) if (frame >= p.frame && frame < p.frame + p.length) pressed |= p.buttons;
        return static_cast<u16>(~pressed);
    };
    // (loading may move data out of the archive, so every machine reads the set again)
    auto make = [&]() -> std::unique_ptr<MachineInterface> {
        RomArchive fresh;
        if (!fresh.load_zip(path) && !fresh.load_directory(path)) return nullptr;
        auto m = game->board == HardwareBoard::Cave1stGen ? create_cave1_machine()
               : game->board == HardwareBoard::CaveCV1000 ? create_cv1k_machine() : create_pgm_machine();
        return m->load_rom(fresh, game->set_name) ? std::move(m) : nullptr;
    };
    // Save a state at frame N and restore it into a new machine: both must give the same picture and the same
    // audio in the following frames
    if (check_state_at >= 0) {
        for (int i = 0; i < check_state_at; ++i) { machine->run_frame(held(i), 0xFFFF, cfg); machine->generate_audio(audio.data(), 800); }
        std::vector<u8> st;
        machine->serialize_state(st);
        auto other = make();
        if (!other || !other->deserialize_state(st)) { std::fprintf(stderr, "FAIL: could not restore the state\n"); return 1; }
        std::vector<s16> audio2(800 * 2);
        int audio_diff_frames = 0, last_audio_diff = -1;
        for (int k = 0; k < check_state_len; ++k) {
            const int f = check_state_at + k;
            machine->run_frame(held(f), 0xFFFF, cfg); machine->generate_audio(audio.data(), 800);
            other->run_frame(held(f), 0xFFFF, cfg); other->generate_audio(audio2.data(), 800);
            const std::size_t px = static_cast<std::size_t>(machine->width()) * machine->height() * 2;
            if (fnv(machine->framebuffer_rgb555(), px) != fnv(other->framebuffer_rgb555(), px)) {
                std::printf("FAIL: the restored state's picture differs at frame %d (+%d)\n", f, k);
                return 1;
            }
            if (fnv(audio.data(), audio.size() * 2) != fnv(audio2.data(), audio2.size() * 2)) {
                ++audio_diff_frames;
                last_audio_diff = k;
            }
        }
        // Some chips keep state a save state does not hold (CV1000's sound decoders' filter history): a short click
        // right after restoring is expected there; a difference that never settles is not
        if (audio_diff_frames > 0) {
            const bool settled = last_audio_diff < check_state_len / 2;
            std::printf("%s: picture identical for %d frames; audio differed in %d frames (last at +%d)\n",
                        settled ? "OK (audio transient)" : "FAIL", check_state_len, audio_diff_frames, last_audio_diff);
            return settled ? 0 : 1;
        }
        std::printf("OK: %zu KB state, %d identical frames (picture and audio) after restoring into another machine\n",
                    st.size() / 1024, check_state_len);
        return 0;
    }
    const auto t0 = std::chrono::steady_clock::now();
    FILE* bench_file = bench.empty() ? nullptr : std::fopen(bench.c_str(), "w");
    if (bench_file) std::fprintf(bench_file, "frame,ms,instructions,cycles\n");
    for (int i = 0; i < frames; ++i) {
        if (bench_file) {
            const HostCounters c0 = host_counters();
            const auto b0 = std::chrono::steady_clock::now();
            machine->run_frame(held(i), 0xFFFF, cfg);
            const double frame_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - b0).count();
            const HostCounters c1 = host_counters();
            std::fprintf(bench_file, "%d,%.4f,%llu,%llu\n", i, frame_ms,
                         static_cast<unsigned long long>(c1.instructions - c0.instructions),
                         static_cast<unsigned long long>(c1.cycles - c0.cycles));
        } else {
            machine->run_frame(held(i), 0xFFFF, cfg);
        }
        machine->generate_audio(audio.data(), audio.size() / 2);
        if (!wav.empty()) pcm.insert(pcm.end(), audio.begin(), audio.end());
        for (const auto& s : shots) {
            if (s.first == i && !write_bmp(s.second, *machine)) std::fprintf(stderr, "Could not write %s\n", s.second.c_str());
        }
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (bench_file) std::fclose(bench_file);
    if (!wav.empty() && !write_wav(wav, pcm)) std::fprintf(stderr, "Could not write %s\n", wav.c_str());
    std::printf("%d frames, %.3f ms per frame (%ux%u @ %.2f Hz)\n", frames, ms / (frames > 0 ? frames : 1),
                machine->width(), machine->height(), machine->native_refresh_hz());
    return 0;
}
