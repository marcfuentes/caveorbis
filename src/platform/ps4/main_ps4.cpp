#include "../platform_interface.hpp"
#include "ps4_video.hpp"
#include "ps4_io.hpp"
#include "ps4_diag.hpp"
#include "../../core/common/profiler.hpp"
#include "../../core/common/rom_loader.hpp"
#include "../../core/common/save_state.hpp"
#include "../../core/common/spsc_queue.hpp"
#include "../../core/machines/machine_interface.hpp"
#include "../../ui/app_ui.hpp"
#include "../../ui/rom_catalog.hpp"

#include <atomic>
#include <chrono>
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
#include <orbis/SystemService.h>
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

static constexpr const char* kSettingsPath = "/data/caveorbis/config/settings.cfg";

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
                            cave::SaveStateManager& save_mgr,
                            cave::Str& error) {
    FILE* llog = std::fopen("/data/caveorbis/logs/launch.log", "a");
    auto lstep = [&](const char* msg) {
        cave::set_activity(msg);
        if (llog) {
            std::fprintf(llog, "%s  [flex_free=%ld MB, large blocks=%zu MB]\n", msg, flex_mem_mb(), cave::large_memory_in_use() >> 20);
            std::fflush(llog);
        }
    };
    auto finish = [&](bool ok) {
        if (llog) std::fclose(llog);
        return ok;
    };
    if (llog) { std::fprintf(llog, "==== CaveOrbis " CAVEORBIS_VERSION "  ROM: %s\n", item.full_path.c_str()); std::fflush(llog); }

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
            error = cave::Str::BadZip;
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
            error = cave::Str::UnknownSet;
            return finish(false);
        }

        lstep("3. create_machine");
        if (board == cave::HardwareBoard::Cave1stGen) machine = cave::create_cave1_machine();
        else if (board == cave::HardwareBoard::CaveCV1000) machine = cave::create_cv1k_machine();
        else machine = cave::create_pgm_machine();
        if (!machine) {
            lstep("3b. create_machine FAILED");
            error = cave::Str::BadSet;
            return finish(false);
        }

        lstep("4. load_rom");
        if (!machine->load_rom(archive, set_name)) {
            lstep("4b. load_rom FAILED");
            machine.reset();
            error = cave::Str::BadSet;
            return finish(false);
        }
        lstep("4c. load_rom ok, releasing zip buffers");
    } // archive (decompressed data) is released here

    lstep("5. launch_rom_item ok");
    return finish(true);
}

// The zip's name without folder or extension, in lower case: what a game's files are named after
static std::string stem_of(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    std::string s = slash == std::string::npos ? path : path.substr(slash + 1);
    const std::size_t dot = s.rfind('.');
    if (dot != std::string::npos) s.resize(dot);
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::vector<cave::GameItem> list_games() {
    std::vector<cave::GameItem> games;
    std::vector<std::string> on_console; // (scan_all_roms lists the console's own first)
    for (const RomItem& rom : scan_all_roms()) {
        const std::string name = stem_of(rom.full_path);
        if (!rom.from_usb) on_console.push_back(name);
        else if (std::find(on_console.begin(), on_console.end(), name) != on_console.end()) continue; // already copied: once is enough
        cave::GameItem g;
        g.path = rom.full_path;
        g.file = rom.display_name;
        g.usb = rom.from_usb;
        const std::string stem = stem_of(rom.full_path);
        if (const cave::CatalogEntry* e = cave::RomCatalog::identify_by_filename(rom.full_path)) {
            g.title = stem == e->set_name ? std::string(e->title) : std::string(e->title) + " (" + stem + ")";
            const std::string set = e->set_name;
            const bool cave68k = set == "donpachi" || set == "ddonpach" || set == "dfeveron" || set == "esprade" || set == "guwange";
            const bool works = e->board == cave::HardwareBoard::CaveCV1000 || (e->board == cave::HardwareBoard::Cave1stGen && cave68k);
            g.support = works ? cave::GameItem::Support::Yes : cave::GameItem::Support::No;
        } else {
            g.title = stem;
            g.support = cave::GameItem::Support::Unknown;
        }
        games.push_back(std::move(g));
    }
    return games;
}

static bool system_is_spanish() {
#if defined(CAVEORBIS_PLATFORM_PS4)
    int32_t language = 0;
    if (sceSystemServiceParamGetInt(ORBIS_SYSTEM_SERVICE_PARAM_ID_LANG, &language) == 0) {
        return language == 3 || language == 20; // Spanish of Spain, and of Latin America
    }
#endif
    return false;
}

static const char* slowdown_name(cave::SlowdownMode mode) {
    return mode == cave::SlowdownMode::None ? "FAST" : mode == cave::SlowdownMode::Reduced ? "LIGHT" : "EXACT";
}

int main() {
    const bool jb_ok = escape_ps4_sandbox();
    ensure_ps4_dirs();
    // (before anything is written over: what the last run left, if it closed on its own, and a USB drive is in)
    const int usb_drives_logged = cave::copy_logs_to_usb();
    for (const char* name : {"/data/caveorbis/logs/launch.log", "/data/caveorbis/logs/perf.log", "/data/caveorbis/logs/crash.log"}) {
        struct stat st{};
        if (stat(name, &st) == 0 && st.st_size > 256 * 1024) std::remove(name);
    }
    cave::install_crash_log();
    FILE* boot_log = std::fopen("/data/caveorbis/logs/boot.log", "w");
    auto log_step = [&](const char* msg) {
        if (boot_log) { std::fprintf(boot_log, "%s\n", msg); std::fflush(boot_log); }
    };
    log_step("CaveOrbis " CAVEORBIS_VERSION " built " __DATE__ " " __TIME__);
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
    constexpr std::size_t kAudioCushion = 8; // grains (43 ms); a frame takes 3 to 4
    struct AudioGrain { cave::s16 samples[cave::Ps4Audio::kGrainSize * 2]; };
    cave::SpscQueue<AudioGrain, 16> audio_queue;
    std::atomic<bool> running{true};
    std::atomic<cave::u32> audio_underruns{0};  // grains the audio output needed but the emulator had not produced
    std::atomic<cave::u32> audio_grains{0};     // grains played from the queue

    std::thread audio_thread([&]() {
        cave::PlatformThreads::pin_to_core(4); // Core 4: Thread_Audio
        AudioGrain grain{};
        bool playing = false; // a few grains are let gather before playing, also after running out: one short gap, not many
        while (running.load(std::memory_order_relaxed)) {
            if (playing && !audio_queue.pop(grain)) {
                playing = false;
                audio_underruns.fetch_add(1, std::memory_order_relaxed);
            } else if (playing) {
                audio_grains.fetch_add(1, std::memory_order_relaxed);
                audio.submit(grain.samples);
                continue;
            }
            if (audio_queue.size() >= kAudioCushion) {
                playing = true;
                continue;
            }
            std::memset(grain.samples, 0, sizeof(grain.samples));
            audio.submit(grain.samples);
        }
    });

    cave::Settings settings;
    settings.load(kSettingsPath);
    cave::AppUi ui(settings);
    ui.set_system_spanish(system_is_spanish());
    ui.set_games(list_games());
    if (!jb_ok) ui.set_status(ui.str(cave::Str::NoSandbox));
    else if (usb_drives_logged > 0) ui.set_status(ui.str(cave::Str::LogsCopied));

    cave::Canvas canvas;
    cave::Canvas toast_canvas(260, 24); // a line of text over the game
    cave::SaveStateManager save_mgr;
    std::unique_ptr<cave::MachineInterface> machine;
    cave::MachineConfig mcfg{};
    std::vector<cave::s16> audio_fifo((cave::Ps4Audio::kSampleRate / 60 + 16 + cave::Ps4Audio::kGrainSize) * 2);
    std::size_t audio_fill = 0; // values pending in audio_fifo, always < one block between frames

    cave::write_selftest_json("/data/caveorbis/logs/selftest.json", telemetry, jit_ok, true);

    bool in_menu = true;
    std::string game_title, game_id;
    cave::u32 latched = 0;       // buttons held on the way out of the menu: the game does not see them until let go
    cave::u32 previous = 0;      // the buttons of the frame before
    bool was_connected = true;
    bool state_unsaved = false;  // a quick save not written to the drive yet
    cave::u32 save_hold_frames = 0, toast_frames = 0, skips_in_row = 0, perf_skipped = 0;
    cave::u32 frames_run = 0;    // since the game was launched or resumed
    cave::u64 frame_num = 0;
    cave::u32 frames_since_launch = 0xFFFFFFFFu; // Detailed log of the first frames after launch
    auto frame_log = [&](const char* msg) {
        cave::set_activity(msg);
        if (frames_since_launch >= 3) return;
        if (FILE* f = std::fopen("/data/caveorbis/logs/launch.log", "a")) {
            std::fprintf(f, "frame %u: %s\n", frames_since_launch, msg);
            std::fclose(f);
        }
    };

    const auto show_menu = [&]() {
        ui.draw(canvas);
        video_direct.present(canvas.pixels(), canvas.width(), canvas.height(), cave::Orientation::Yoko, false, false);
    };
    const auto show_busy = [&](const std::string& text) {
        ui.draw(canvas);
        cave::AppUi::draw_busy(canvas, text);
        video_direct.present(canvas.pixels(), canvas.width(), canvas.height(), cave::Orientation::Yoko, false, false);
    };
    const auto toast = [&](cave::Str what) {
        toast_canvas.clear(cave::rgb(30, 34, 54));
        const std::string text = ui.str(what);
        toast_canvas.text((toast_canvas.width() - cave::Canvas::text_width(text)) / 2, 4, text, cave::rgb(232, 232, 240));
        toast_frames = 100;
    };
    const auto orientation = [&]() { return cave::orientation_for(settings.rotation, machine->default_orientation()); };

    // Save states: one a game, kept in memory and on the console's drive. The file is named after the version too: a
    // state is only good for the build that wrote it
    const auto state_path = [&]() { return "/data/caveorbis/states/" + game_id + "_" CAVEORBIS_VERSION ".state"; };
    const auto has_state = [&]() {
        struct stat st{};
        return stat(state_path().c_str(), &st) == 0 || state_unsaved;
    };
    const auto save_to_memory = [&]() {
        std::vector<cave::u8> data;
        return machine->serialize_state(data) && save_mgr.save_to_ram(0, frame_num, data.data(), data.size());
    };
    const auto save_to_drive = [&]() {
        state_unsaved = !save_mgr.compress_and_write(0, state_path());
        return !state_unsaved;
    };
    const auto load_state = [&]() {
        std::vector<cave::u8> data;
        if (!save_mgr.load_from_ram(0, data)) {
            if (!save_mgr.read_and_decompress(0, state_path()) || !save_mgr.load_from_ram(0, data)) return false;
        }
        return machine->deserialize_state(data);
    };

    const auto show_pause = [&]() {
        ui.show_pause(game_title, machine->framebuffer_rgb555(), machine->width(), machine->height(), orientation());
    };
    const auto pause = [&]() {
        in_menu = true;
        frames_run = 0;
        show_pause();
        machine->flush_saves(); // (the console closes an application without a word: nothing is left for later)
        if (state_unsaved) {
            show_busy(ui.str(cave::Str::Saving));
            save_to_drive();
        }
        ui.set_has_state(has_state());
    };
    const auto resume = [&](cave::u32 held) {
        in_menu = false;
        latched = held;
        frames_run = 0;
        save_hold_frames = 0;
    };
    const auto run_command = [&](const cave::UiCommand& command, const cave::PadState& pad) {
        switch (command.action) {
            case cave::UiAction::Launch: {
                const cave::GameItem game = ui.games()[command.game];
                show_busy(std::string(ui.str(cave::Str::Loading)) + " " + game.title + "...");
                RomItem rom;
                rom.full_path = game.path;
                rom.display_name = game.file;
                rom.from_usb = game.usb;
                cave::Str error = cave::Str::BadSet;
                if (!launch_rom_item(rom, machine, save_mgr, error)) {
                    ui.set_status(game.title + ": " + ui.str(error));
                    break;
                }
                game_title = game.title;
                game_id = stem_of(game.path);
                state_unsaved = false;
                ui.set_status("");
                if (FILE* f = std::fopen("/data/caveorbis/logs/perf.log", "a")) {
                    std::fprintf(f, "== " CAVEORBIS_VERSION " %s\n", game.file.c_str());
                    std::fclose(f);
                }
                frames_since_launch = 0;
                toast_frames = 0;
                resume(pad.buttons);
                break;
            }
            case cave::UiAction::Resume: resume(pad.buttons); break;
            case cave::UiAction::Reset:
                machine->reset();
                resume(pad.buttons);
                break;
            case cave::UiAction::ExitGame:
                machine->flush_saves();
                machine.reset();
                save_mgr.reserve_for_board(0);
                toast_frames = 0;
                ui.show_list();
                break;
            case cave::UiAction::SaveState: {
                show_busy(ui.str(cave::Str::Saving));
                const bool ok = save_to_memory() && save_to_drive();
                ui.set_status(ui.str(ok ? cave::Str::Saved : cave::Str::SaveFailed));
                ui.set_has_state(has_state());
                break;
            }
            case cave::UiAction::LoadState:
                show_busy(std::string(ui.str(cave::Str::Loading)) + "...");
                if (load_state()) {
                    toast(cave::Str::Loaded);
                    resume(pad.buttons);
                } else {
                    ui.set_status(ui.str(cave::Str::LoadFailed));
                }
                break;
            case cave::UiAction::ImportUsb: {
                std::vector<RomItem> found;
                scan_usb_zips(found);
                int copied = 0;
                for (std::size_t i = 0; i < found.size(); ++i) {
                    show_busy(std::string(ui.str(cave::Str::Copying)) + " " + std::to_string(i + 1) + "/" +
                              std::to_string(found.size()) + ": " + found[i].display_name);
                    copied += copy_file_buffered(found[i].full_path, "/data/caveorbis/roms/" + found[i].display_name) ? 1 : 0;
                }
                ui.set_games(list_games());
                ui.set_status(copied ? std::to_string(copied) + " " + ui.str(cave::Str::Copied) : std::string(ui.str(cave::Str::NothingToCopy)));
                break;
            }
            case cave::UiAction::Rescan:
                ui.set_games(list_games());
                ui.set_status(std::to_string(ui.games().size()) + " " + ui.str(cave::Str::Found));
                break;
            case cave::UiAction::CopyLogs:
                show_busy(ui.str(cave::Str::CopyLogs));
                ui.set_status(ui.str(cave::copy_logs_to_usb() > 0 ? cave::Str::LogsCopied : cave::Str::NoDrive));
                break;
            case cave::UiAction::SettingsChanged:
                settings.save(kSettingsPath);
                break;
            case cave::UiAction::None: break;
        }
    };

    // Performance diagnostics: /data/caveorbis/logs/perf.log, one line every 300 emulated frames
    using PerfClock = std::chrono::steady_clock;
    auto perf_last = PerfClock::now();
    double perf_sum_ms = 0, perf_worst_ms = 0, perf_cpu_sum = 0, perf_cpu_worst = 0;
    cave::u32 perf_n = 0, perf_slow = 0, perf_under_prev = 0;
    while (running.load(std::memory_order_relaxed)) {
        const cave::PadState pad = input.poll(); // (as late as can be: straight before the frame it goes into)
        const bool menu_pressed = cave::menu_held(pad.buttons) && !cave::menu_held(previous);
        const bool unplugged = was_connected && !pad.connected;
        const cave::u32 newly = pad.buttons & ~previous;
        previous = pad.buttons;
        was_connected = pad.connected;

        if (!in_menu && (menu_pressed || unplugged)) pause();
        if (in_menu) {
            run_command(ui.update(pad), pad);
            if (in_menu) show_menu();
            continue;
        }

        latched &= pad.buttons;
        cave::u32 held = pad.buttons & ~latched;
        if (settings.left_stick) held |= cave::stick_directions(pad.lx, pad.ly, settings.dead_zone);

        // Quick save (held, so that it is not done by accident) and quick load
        if (held & settings.bindings.of(cave::Action::SaveState)) {
            if (++save_hold_frames == 24 && save_to_memory()) {
                state_unsaved = true;
                toast(cave::Str::QuickSaved);
            }
        } else {
            save_hold_frames = 0;
        }
        if (newly & ~latched & settings.bindings.of(cave::Action::LoadState)) toast(load_state() ? cave::Str::Loaded : cave::Str::LoadFailed);

        const cave::u16 p1 = cave::game_input(held, settings.bindings, settings.autofire_hz, frame_num);

        // Behind (the sound is about to run out): the emulation goes on and this picture is left out, two in a row
        // at the most. Late pictures are seen far less than broken sound is heard
        const bool skip_picture = ++frames_run > 60 && skips_in_row < 2 && audio_queue.size() < 5;
        skips_in_row = skip_picture ? skips_in_row + 1 : 0;
        perf_skipped += skip_picture ? 1 : 0;

        mcfg.slowdown = settings.timing;
        mcfg.headless = skip_picture && machine->can_skip_drawing();
        frame_log("run_frame begin");
        {
            cave::ScopedTimer timer(telemetry.cpu_ms);
            machine->run_frame(p1, 0xFFFF, mcfg);
        }
        frame_log("run_frame done");

        // One video frame at 60 Hz is 800 samples; the audio output consumes them in blocks of 256
        // (a few samples more or less keep the queue near its middle: the picture's clock and the sound's are not one)
        const int spare = static_cast<int>(audio_queue.size()) - static_cast<int>(kAudioCushion);
        const std::size_t samples = static_cast<std::size_t>(static_cast<int>(cave::Ps4Audio::kSampleRate / 60) - std::clamp(spare, -4, 4));
        constexpr std::size_t kGrainValues = cave::Ps4Audio::kGrainSize * 2;
        machine->generate_audio(audio_fifo.data() + audio_fill, samples);
        audio_fill += samples * 2;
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
        if (!skip_picture) {
            video_direct.present(machine->framebuffer_rgb555(), machine->width(), machine->height(), orientation(),
                                 settings.fill_height, settings.scanlines, toast_frames ? &toast_canvas : nullptr);
        }
        if (toast_frames) --toast_frames;
        frame_log("present done");
        if (frames_since_launch < 3) frames_since_launch++;
        frame_num++;

        const auto now = PerfClock::now();
        const double dt = std::chrono::duration<double, std::milli>(now - perf_last).count();
        perf_last = now;
        if (dt > 250.0) { // came from the menu or a long stall: start a new window
            perf_n = 0; perf_sum_ms = perf_worst_ms = perf_cpu_sum = perf_cpu_worst = 0; perf_slow = 0;
            perf_under_prev = audio_underruns.load();
            continue;
        }
        perf_sum_ms += dt; perf_worst_ms = std::max(perf_worst_ms, dt);
        perf_cpu_sum += telemetry.cpu_ms; perf_cpu_worst = std::max(perf_cpu_worst, telemetry.cpu_ms);
        if (dt > 18.5) perf_slow++;
        if (++perf_n == 300) {
            const cave::u32 under = audio_underruns.load();
            if (FILE* f = std::fopen("/data/caveorbis/logs/perf.log", "a")) {
                std::fprintf(f, "frame %llu [%s]: fps %.2f | frame avg %.2f ms worst %.2f ms | run_frame avg %.2f ms worst %.2f ms | "
                                "frames over 18.5 ms: %u/300 | pictures skipped %u | audio underruns +%u (total %u of %u grains)\n",
                             static_cast<unsigned long long>(frame_num), slowdown_name(settings.timing), 300.0 * 1000.0 / perf_sum_ms,
                             perf_sum_ms / 300.0, perf_worst_ms, perf_cpu_sum / 300.0, perf_cpu_worst,
                             perf_slow, perf_skipped, under - perf_under_prev, under, audio_grains.load());
                std::fclose(f);
            }
            perf_n = 0; perf_sum_ms = perf_worst_ms = perf_cpu_sum = perf_cpu_worst = 0; perf_slow = 0;
            perf_under_prev = under;
            perf_skipped = 0;
        }
    }

    running.store(false);
    if (audio_thread.joinable()) audio_thread.join();
    audio.shutdown();
    video_piglet.shutdown();
    video_direct.shutdown();
    return 0;
}
