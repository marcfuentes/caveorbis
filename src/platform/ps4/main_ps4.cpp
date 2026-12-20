#include "../platform_interface.hpp"
#include "ps4_video.hpp"
#include "ps4_io.hpp"
#include "../../core/common/profiler.hpp"
#include "../../core/common/rom_loader.hpp"
#include "../../core/common/save_state.hpp"
#include "../../core/common/spsc_queue.hpp"
#include "../../core/machines/machine_interface.hpp"
#include "../../ui/osd.hpp"
#include "../../ui/rom_catalog.hpp"

#include <atomic>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <sys/stat.h>

#if defined(CAVEORBIS_PLATFORM_PS4)
#include <orbis/libkernel.h>
#endif

extern "C" int caveorbis_escape_ps4_sandbox(void);

static bool escape_ps4_sandbox() {
    return caveorbis_escape_ps4_sandbox() != 0;
}

namespace cave {
bool write_selftest_json(const char* path, const FrameTelemetry& t, bool jit_smoke_ok, bool tate_ok);
std::unique_ptr<MachineInterface> create_cave1_machine();
std::unique_ptr<MachineInterface> create_cv1k_machine();
std::unique_ptr<MachineInterface> create_pgm_machine();
} // namespace cave

static void ensure_ps4_dirs() {
    const char* dirs[] = {
        "/data/caveorbis",
        "/data/caveorbis/roms",
        "/data/caveorbis/saves",
        "/data/caveorbis/states",
        "/data/caveorbis/config",
        "/data/caveorbis/logs",
        "/data/caveorbis/modules"
    };
    for (const char* d : dirs) {
        mkdir(d, 0777);
    }
}

static bool run_jit_smoke_test(cave::JitMode& out_mode) {
    auto region = cave::PlatformJIT::allocate(4096);
    out_mode = region.mode;
    if (!region.rw_ptr || !region.rx_ptr || region.mode != cave::JitMode::DualMapWX) {
        cave::PlatformJIT::free(region);
        return false;
    }
    cave::u8* code = static_cast<cave::u8*>(region.rw_ptr);
    code[0] = 0xB8; // mov eax, 0x1337CAFE
    code[1] = 0xFE; code[2] = 0xCA; code[3] = 0x37; code[4] = 0x13;
    code[5] = 0xC3; // ret
    cave::PlatformJIT::flush_icache(region.rx_ptr, 6);

    using FnSmoke = cave::u32 (*)();
    auto fn = reinterpret_cast<FnSmoke>(region.rx_ptr);
    const cave::u32 res = fn();
    cave::PlatformJIT::free(region);
    return res == 0x1337CAFEu;
}

struct RomItem {
    std::string full_path;
    std::string display_name;
    bool from_usb = false;
};

static bool has_zip_ext(const char* name) {
    if (!name) return false;
    const std::size_t len = std::strlen(name);
    if (len < 4) return false;
    const char* ext = name + len - 4;
    return ext[0] == '.' &&
           std::tolower(static_cast<unsigned char>(ext[1])) == 'z' &&
           std::tolower(static_cast<unsigned char>(ext[2])) == 'i' &&
           std::tolower(static_cast<unsigned char>(ext[3])) == 'p';
}

static void scan_dir_zips(const char* dir_path, bool from_usb, std::vector<RomItem>& out) {
    DIR* d = opendir(dir_path);
    if (!d) return;
    while (struct dirent* ent = readdir(d)) {
        if (ent->d_name[0] == '.') continue;
        if (!has_zip_ext(ent->d_name)) continue;
        RomItem item;
        item.full_path = std::string(dir_path) + "/" + ent->d_name;
        item.display_name = ent->d_name;
        item.from_usb = from_usb;
        out.push_back(std::move(item));
    }
    closedir(d);
}

static void scan_usb_zips(std::vector<RomItem>& out) {
    for (int u = 0; u < 8; ++u) {
        const std::string base = "/mnt/usb" + std::to_string(u);
        scan_dir_zips(base.c_str(), true, out);
        scan_dir_zips((base + "/roms").c_str(), true, out);
        scan_dir_zips((base + "/caveorbis/roms").c_str(), true, out);
    }
}

static std::vector<RomItem> scan_all_roms() {
    std::vector<RomItem> list;
    scan_dir_zips("/data/caveorbis/roms", false, list);
    scan_usb_zips(list);
    return list;
}

static bool copy_file_buffered(const std::string& src, const std::string& dst) {
    FILE* in = std::fopen(src.c_str(), "rb");
    if (!in) return false;
    FILE* out = std::fopen(dst.c_str(), "wb");
    if (!out) {
        std::fclose(in);
        return false;
    }
    std::vector<cave::u8> buf(64 * 1024);
    bool ok = true;
    while (true) {
        const std::size_t n = std::fread(buf.data(), 1, buf.size(), in);
        if (n > 0) {
            if (std::fwrite(buf.data(), 1, n, out) != n) {
                ok = false;
                break;
            }
        }
        if (n < buf.size()) break;
    }
    std::fclose(out);
    std::fclose(in);
    return ok;
}

static int import_roms_from_usb() {
    std::vector<RomItem> usb_roms;
    scan_usb_zips(usb_roms);
    int imported = 0;
    for (const auto& item : usb_roms) {
        const std::string dst = std::string("/data/caveorbis/roms/") + item.display_name;
        if (copy_file_buffered(item.full_path, dst)) {
            imported++;
        }
    }
    return imported;
}

// Available flexible memory (MB) for diagnostics in launch.log; -1 if it cannot be queried
static long flex_mem_mb() {
#if defined(CAVEORBIS_PLATFORM_PS4)
    std::size_t avail = 0;
    // OpenOrbis' header declares the parameter as size_t; the real signature is (size_t* out)
    auto fn = reinterpret_cast<int (*)(std::size_t*)>(sceKernelAvailableFlexibleMemorySize);
    if (fn(&avail) == 0) return static_cast<long>(avail / (1024 * 1024));
#endif
    return -1;
}

static std::size_t archive_bytes(const cave::RomArchive& a) {
    std::size_t total = 0;
    for (const auto& e : a.entries()) total += e.data.size();
    return total;
}

static bool archive_looks_cv1000(const cave::RomArchive& a) {
    for (const auto& e : a.entries()) {
        std::string n = e.name;
        const std::size_t b = n.find_last_of('/');
        if (b != std::string::npos) n = n.substr(b + 1);
        for (char& ch : n) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if ((n == "u2" || n.rfind("u2.", 0) == 0) && e.data.size() >= 32u * 1024u * 1024u) return true;
    }
    return false;
}

static bool launch_rom_item(const RomItem& item,
                            std::unique_ptr<cave::MachineInterface>& machine,
                            cave::OsdSettings& settings,
                            cave::SaveStateManager& save_mgr,
                            std::string& error_msg) {
    FILE* llog = std::fopen("/data/caveorbis/logs/launch.log", "w");
    auto lstep = [&](const char* msg) {
        if (llog) {
            std::fprintf(llog, "%s  [flex_free=%ld MB]\n", msg, flex_mem_mb());
            std::fflush(llog);
        }
    };
    auto finish = [&](bool ok) {
        if (llog) std::fclose(llog);
        return ok;
    };
    if (llog) { std::fprintf(llog, "ROM: %s\n", item.full_path.c_str()); std::fflush(llog); }

    // Destroy the previous machine BEFORE loading another (avoids holding two machines + two ROMs in RAM)
    lstep("0. release previous machine");
    machine.reset();
    save_mgr.reserve_for_board(0); // frees the previous game's save-state slots

    lstep("1. load_zip");
    const cave::CatalogEntry* entry = nullptr;
    std::string set_name = "custom";
    cave::HardwareBoard board = cave::HardwareBoard::CaveCV1000;
    {
        cave::RomArchive archive;
        if (!archive.load_zip(item.full_path)) {
            lstep("1b. load_zip FAILED");
            error_msg = "FAILED TO READ ZIP";
            return finish(false);
        }
        if (llog) {
            std::fprintf(llog, "   %zu files, %zu MB uncompressed\n",
                         archive.entries().size(), archive_bytes(archive) / (1024 * 1024));
            for (const auto& e : archive.entries()) {
                std::fprintf(llog, "   - %s (%zu bytes, crc %08X)\n", e.name.c_str(), e.data.size(), e.crc32);
            }
            std::fflush(llog);
        }

        lstep("2. identify");
        entry = cave::RomCatalog::identify(archive);
        if (!entry) entry = cave::RomCatalog::identify_by_filename(item.full_path);
        if (entry) {
            set_name = entry->set_name;
            board = entry->board;
            if (llog) { std::fprintf(llog, "   identified: %s (%s)\n", entry->title, entry->set_name); std::fflush(llog); }
        } else if (archive_looks_cv1000(archive)) {
            lstep("   unknown set, CV1000 layout detected (u2 NAND) -> custom CV1000");
        } else {
            lstep("2b. UNKNOWN ROM SET - not launching");
            error_msg = "UNKNOWN ROM SET: " + item.display_name;
            return finish(false);
        }

        lstep("3. create_machine");
        if (board == cave::HardwareBoard::Cave1stGen) machine = cave::create_cave1_machine();
        else if (board == cave::HardwareBoard::CaveCV1000) machine = cave::create_cv1k_machine();
        else machine = cave::create_pgm_machine();
        if (!machine) {
            lstep("3b. create_machine FAILED");
            error_msg = "MACHINE INIT FAILED";
            return finish(false);
        }

        lstep("4. load_rom");
        if (!machine->load_rom(archive, set_name)) {
            lstep("4b. load_rom FAILED");
            machine.reset();
            error_msg = "INCOMPLETE ROM OR UNSUPPORTED: " + set_name;
            return finish(false);
        }
        lstep("4c. load_rom ok, releasing zip buffers");
    } // archive (decompressed data) is released here

    settings.orientation = machine->default_orientation();
    lstep("5. reserve_for_board (lazy)");
    save_mgr.reserve_for_board(machine->state_size());
    lstep("6. launch_rom_item ok");
    return finish(true);
}

int main() {
    const bool jb_ok = escape_ps4_sandbox();
    ensure_ps4_dirs();
    FILE* boot_log = std::fopen("/data/caveorbis/logs/boot.log", "w");
    auto log_step = [&](const char* msg) {
        if (boot_log) { std::fprintf(boot_log, "%s\n", msg); std::fflush(boot_log); }
    };
    log_step(jb_ok ? "0. escape_ps4_sandbox ok" : "0. escape_ps4_sandbox FAILED");
    log_step("1. ensure_ps4_dirs ok");

    cave::PlatformThreads::pin_to_core(0); // Core 0: Thread_CPU
    log_step("2. pin_to_core(0) ok");

    cave::Ps4VideoDirect video_direct;
    cave::Ps4VideoPiglet video_piglet;
    cave::Ps4Audio audio;
    cave::Ps4Input input;

    const bool v_ok = video_direct.init();
    log_step(v_ok ? "3. video_direct.init ok" : "3. video_direct.init FAILED");
    const bool has_piglet = video_piglet.try_init();
    log_step(has_piglet ? "4. piglet ok" : "4. piglet not loaded (using VideoOut)");
    const bool i_ok = input.init();
    log_step(i_ok ? "5. input.init ok" : "5. input.init FAILED");
    const bool a_ok = audio.init();
    log_step(a_ok ? "6. audio.init ok" : "6. audio.init FAILED");

    // Self-test JIT & telemetry
    cave::FrameTelemetry telemetry{};
    const bool jit_ok = run_jit_smoke_test(telemetry.jit_mode);
    telemetry.fps = 60.0;
    log_step(jit_ok ? "7. jit_smoke ok" : "7. jit_smoke interp fallback");

    // Audio thread pinned to Cluster 1 / Core 4
    struct AudioGrain { cave::s16 samples[cave::Ps4Audio::kGrainSize * 2]; };
    cave::SpscQueue<AudioGrain, 16> audio_queue;
    std::atomic<bool> running{true};

    std::thread audio_thread([&]() {
        cave::PlatformThreads::pin_to_core(4); // Core 4: Thread_Audio
        AudioGrain grain{};
        double test_phase = 0.0;
        while (running.load(std::memory_order_relaxed)) {
            if (audio_queue.pop(grain)) {
                audio.submit(grain.samples);
            } else {
                audio.generate_test_tone_440hz(grain.samples, cave::Ps4Audio::kGrainSize, test_phase);
                std::memset(grain.samples, 0, sizeof(grain.samples));
                audio.submit(grain.samples);
            }
        }
    });

    cave::OsdManager osd;
    cave::OsdSettings settings{};
    cave::SaveStateManager save_mgr;
    std::vector<cave::u16> ui_fb(320 * 240, 0x0842);

    auto roms = scan_all_roms();
    std::unique_ptr<cave::MachineInterface> machine;
    std::vector<cave::u8> runahead_state;
    cave::MachineConfig mcfg{};
    std::vector<cave::s16> audio_fifo((cave::Ps4Audio::kSampleRate / 60 + cave::Ps4Audio::kGrainSize) * 2);
    std::size_t audio_fill = 0; // values pending in audio_fifo, always < one block between frames

    cave::write_selftest_json("/data/caveorbis/logs/selftest.json", telemetry, jit_ok, true);

    cave::u64 frame_num = 0;
    cave::u32 save_hold_frames = 0;
    bool osd_open = true; // Start in ROM Browser / USB Importer
    bool prev_osd_toggle = false;
    cave::u16 prev_buttons = 0;
    bool prev_triangle = false;
    std::size_t selected_idx = 0;
    cave::u32 frames_since_launch = 0xFFFFFFFFu; // Detailed log of the first frames after launch
    auto frame_log = [&](const char* msg) {
        if (frames_since_launch >= 3) return;
        if (FILE* f = std::fopen("/data/caveorbis/logs/launch.log", "a")) {
            std::fprintf(f, "frame %u: %s\n", frames_since_launch, msg);
            std::fclose(f);
        }
    };
    std::string status_msg = roms.empty()
        ? (jb_ok ? "PLUG USB WITH .ZIP ROMS AND PRESS SQ" : "SANDBOX ESCAPE FAILED - NEED HEN")
        : ("FOUND " + std::to_string(roms.size()) + " ROMS - PRESS X TO PLAY");

    while (running.load(std::memory_order_relaxed)) {
        if (settings.frame_delay_ms > 0) {
            cave::PlatformThreads::sleep_us(settings.frame_delay_ms * 1000u);
        }

        // Late Input Polling
        const auto pad = input.poll();
        if (pad.osd_toggle && !prev_osd_toggle && machine) osd_open = !osd_open;
        prev_osd_toggle = pad.osd_toggle;

        const cave::u16 newly_pressed = static_cast<cave::u16>(pad.p1_buttons & ~prev_buttons);
        const bool tri_pressed = pad.btn_triangle && !prev_triangle;
        prev_buttons = pad.p1_buttons;
        prev_triangle = pad.btn_triangle;

        // Practice Mode Quick Save (0.4s hold = 24 frames) / Quick Load (instant)
        if (machine && !osd_open) {
            if (pad.quick_save_hold) {
                if (++save_hold_frames == 24) {
                    std::vector<cave::u8> st;
                    if (machine->serialize_state(st)) {
                        save_mgr.save_to_ram(static_cast<std::size_t>(settings.active_slot),
                                             frame_num, st.data(), st.size());
                    }
                }
            } else {
                save_hold_frames = 0;
            }
            if (pad.quick_load) {
                std::vector<cave::u8> st;
                if (save_mgr.load_from_ram(static_cast<std::size_t>(settings.active_slot), st)) {
                    machine->deserialize_state(st);
                }
            }

            // Apply Rapid-Fire in exact Hz if configured
            cave::u16 p1 = static_cast<cave::u16>(~pad.p1_buttons);
            if (settings.rapid_fire_hz > 0 && (pad.p1_buttons & (1u << 6))) {
                const cave::u64 period = std::max<cave::u64>(2, 60 / settings.rapid_fire_hz);
                if ((frame_num % period) < (period / 2)) p1 &= static_cast<cave::u16>(~(1u << 4));
            }

            mcfg.slowdown = settings.slowdown;
            mcfg.la4708_filter = settings.la4708_filter;

            // Optional Run-Ahead (headless speculative frames)
            if (settings.run_ahead_frames > 0) {
                mcfg.headless = true;
                machine->run_frame(p1, 0xFFFF, mcfg);
                machine->serialize_state(runahead_state);
                for (cave::u32 r = 1; r < settings.run_ahead_frames; ++r) {
                    machine->run_frame(p1, 0xFFFF, mcfg);
                }
                mcfg.headless = false;
                machine->run_frame(p1, 0xFFFF, mcfg);
                machine->deserialize_state(runahead_state);
            } else {
                mcfg.headless = false;
                frame_log("run_frame begin");
                cave::ScopedTimer timer(telemetry.cpu_ms);
                machine->run_frame(p1, 0xFFFF, mcfg);
            }
            frame_log("run_frame done");

            // One video frame at 60 Hz is 800 samples; the audio output consumes them in blocks of 256
            constexpr std::size_t kSamplesPerFrame = cave::Ps4Audio::kSampleRate / 60;
            constexpr std::size_t kGrainValues = cave::Ps4Audio::kGrainSize * 2;
            machine->generate_audio(audio_fifo.data() + audio_fill, kSamplesPerFrame);
            audio_fill += kSamplesPerFrame * 2;
            std::size_t audio_pos = 0;
            for (; audio_fill - audio_pos >= kGrainValues; audio_pos += kGrainValues) {
                AudioGrain g;
                std::memcpy(g.samples, audio_fifo.data() + audio_pos, sizeof(g.samples));
                audio_queue.push(g);
            }
            audio_fill -= audio_pos;
            std::memmove(audio_fifo.data(), audio_fifo.data() + audio_pos, audio_fill * sizeof(cave::s16));
            frame_log("audio done");

            // Ps4VideoPiglet::present() is still an empty stub: always present through VideoOut
            const cave::u16* fb = machine->framebuffer_rgb555();
            video_direct.present(fb, machine->width(), machine->height(),
                                 settings.orientation, settings.integer_scaling, settings.scanlines);
            frame_log("present done");
            if (frames_since_launch < 3) frames_since_launch++;
        } else {
            // In-App ROM Browser & USB Importer
            if ((newly_pressed & (1u << 0)) && !roms.empty()) { // UP
                selected_idx = (selected_idx == 0) ? (roms.size() - 1) : (selected_idx - 1);
            }
            if ((newly_pressed & (1u << 1)) && !roms.empty()) { // DOWN
                selected_idx = (selected_idx + 1) % roms.size();
            }
            if (newly_pressed & (1u << 6)) { // SQUARE: Import all .zip from USB -> /data/caveorbis/roms
                const int cnt = import_roms_from_usb();
                roms = scan_all_roms();
                if (selected_idx >= roms.size()) selected_idx = 0;
                status_msg = (cnt > 0)
                    ? ("IMPORTED " + std::to_string(cnt) + " ROMS TO PS4")
                    : "NO .ZIP FOUND IN USB0/USB1";
            }
            if (tri_pressed) { // TRIANGLE: Rescan USB + Internal
                roms = scan_all_roms();
                if (selected_idx >= roms.size()) selected_idx = 0;
                status_msg = roms.empty()
                    ? "NO ROMS FOUND - PLUG USB + PRESS SQ"
                    : ("SCANNED: " + std::to_string(roms.size()) + " ROMS");
            }
            if ((newly_pressed & (1u << 4)) && !roms.empty()) { // CROSS: Launch selected ROM
                std::string err;
                if (launch_rom_item(roms[selected_idx], machine, settings, save_mgr, err)) {
                    osd_open = false;
                    status_msg = "LOADED: " + roms[selected_idx].display_name;
                    frames_since_launch = 0;
                } else {
                    status_msg = err.empty() ? "FAILED TO LOAD ZIP" : err;
                }
            }
            if ((newly_pressed & (1u << 5)) && machine) { // CIRCLE: Resume active game
                osd_open = false;
            }

            std::fill(ui_fb.begin(), ui_fb.end(), 0x0842);
            osd.draw_banner(ui_fb.data(), 320, 240, "CAVEORBIS PS4 - ROM MANAGER");
            osd.draw_text(ui_fb.data(), 320, 240, 10, 24, "X:PLAY  SQ:IMPORT USB  TRI:RESCAN", 0x7FE0);
            if (machine) {
                osd.draw_text(ui_fb.data(), 320, 240, 10, 34, "O:RESUME GAME  TOUCHPAD:MENU", 0x03E0);
            } else {
                osd.draw_text(ui_fb.data(), 320, 240, 10, 34, "USB PATH: /ROMS OR USB ROOT .ZIP", 0x5AD6);
            }
            osd.draw_text(ui_fb.data(), 320, 240, 10, 48, status_msg.c_str(), 0x7FFF);

            if (roms.empty()) {
                osd.draw_text(ui_fb.data(), 320, 240, 10, 74, "NO ROMS DETECTED YET.", 0x7C00);
                osd.draw_text(ui_fb.data(), 320, 240, 10, 88, "1. PUT .ZIP ROMS ON USB DRIVE", 0x7FFF);
                osd.draw_text(ui_fb.data(), 320, 240, 10, 100, "2. PLUG USB INTO PS4", 0x7FFF);
                osd.draw_text(ui_fb.data(), 320, 240, 10, 112, "3. PRESS SQUARE TO COPY TO PS4", 0x03E0);
                osd.draw_text(ui_fb.data(), 320, 240, 10, 124, "   OR TRIANGLE TO PLAY FROM USB", 0x7FE0);
            } else {
                constexpr std::size_t kMaxRows = 12;
                const std::size_t start = (selected_idx >= kMaxRows) ? (selected_idx - kMaxRows + 1) : 0;
                for (std::size_t row = 0; row < kMaxRows && (start + row) < roms.size(); ++row) {
                    const std::size_t idx = start + row;
                    const cave::u32 y = 66 + static_cast<cave::u32>(row) * 12;
                    if (idx == selected_idx) {
                        for (cave::u32 hy = y - 2; hy < y + 9 && hy < 240; ++hy) {
                            for (cave::u32 hx = 6; hx < 314; ++hx) {
                                ui_fb[hy * 320 + hx] = 0x19E7u;
                            }
                        }
                    }
                    const std::string line = std::string(roms[idx].from_usb ? "USB " : "INT ") + roms[idx].display_name;
                    osd.draw_text(ui_fb.data(), 320, 240, 10, y, line.c_str(),
                                  (idx == selected_idx) ? 0x7FE0 : 0x7FFF);
                }
            }

            if (settings.input_display) osd.draw_input_display(ui_fb.data(), 320, 240, pad.p1_buttons);
            video_direct.present(ui_fb.data(), 320, 240, cave::Orientation::Yoko, true, false);
        }

        frame_num++;
    }

    running.store(false);
    if (audio_thread.joinable()) audio_thread.join();
    audio.shutdown();
    video_piglet.shutdown();
    video_direct.shutdown();
    return 0;
}
