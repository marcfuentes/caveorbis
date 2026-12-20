#include "../src/core/common/save_state.hpp"
#include "../src/core/machines/machine_interface.hpp"
#include "../src/ui/osd.hpp"
#include "test_support.hpp"
#include <cstdio>
#include <memory>
#include <vector>

namespace cave {
std::unique_ptr<MachineInterface> create_cave1_machine();
std::unique_ptr<MachineInterface> create_cv1k_machine();
std::unique_ptr<MachineInterface> create_pgm_machine();
} // namespace cave

int run_savestate_tests() {
    cave::SaveStateManager mgr;
    mgr.reserve_for_board(4096);

    std::vector<cave::u8> payload(2048);
    for (std::size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<cave::u8>((i * 7) & 0xFF);

    if (!mgr.save_to_ram(0, 120, payload.data(), payload.size())) {
        std::printf("FAIL test_savestate: save_to_ram failed\n");
        return 1;
    }

    std::vector<cave::u8> loaded;
    if (!mgr.load_from_ram(0, loaded) || loaded != payload) {
        std::printf("FAIL test_savestate: load_from_ram mismatch\n");
        return 1;
    }

    if (!mgr.compress_and_write(0, "/tmp/caveorbis_test_state.lz4")) {
        std::printf("FAIL test_savestate: LZ4 compress_and_write failed\n");
        return 1;
    }
    if (!mgr.read_and_decompress(1, "/tmp/caveorbis_test_state.lz4")) {
        std::printf("FAIL test_savestate: LZ4 read_and_decompress failed\n");
        return 1;
    }
    std::vector<cave::u8> loaded_lz4;
    if (!mgr.load_from_ram(1, loaded_lz4) || loaded_lz4 != payload) {
        std::printf("FAIL test_savestate: LZ4 roundtrip mismatch\n");
        return 1;
    }

    // Verify OSD 5x7 bitmap font renders actual non-background pixels
    std::vector<cave::u16> fb(320 * 240, 0);
    cave::OsdManager osd;
    osd.draw_text(fb.data(), 320, 240, 10, 10, "CAVEORBIS 60FPS", 0x7FFF);
    int lit = 0;
    for (cave::u16 px : fb) if (px == 0x7FFF) lit++;
    if (lit < 50) {
        std::printf("FAIL test_savestate: OSD bitmap text rendered too few pixels (%d)\n", lit);
        return 1;
    }

    // CV1000: a state saved after some frames, restored into a second machine, gives the same next frames
    {
        cave::RomArchive arch;
        cave::testing::add_synthetic_cv1k_set(arch);
        auto a = cave::create_cv1k_machine();
        if (!a->load_rom(arch, "test")) {
            std::printf("FAIL test_savestate: could not load the synthetic CV1000 set\n");
            return 1;
        }
        cave::MachineConfig cfg{};
        for (int i = 0; i < 5; ++i) a->run_frame(0xFFFF, 0xFFFF, cfg);
        std::vector<cave::u8> st;
        if (!a->serialize_state(st) || st.size() < 64u * 1024 * 1024) {
            std::printf("FAIL test_savestate: CV1000 state is missing or too small (%zu bytes)\n", st.size());
            return 1;
        }
        cave::RomArchive arch2;
        cave::testing::add_synthetic_cv1k_set(arch2);
        auto b = cave::create_cv1k_machine();
        if (!b->load_rom(arch2, "test") || !b->deserialize_state(st)) {
            std::printf("FAIL test_savestate: CV1000 state could not be restored\n");
            return 1;
        }
        std::vector<cave::u8> sa, sb;
        for (int i = 0; i < 3; ++i) {
            a->run_frame(0xFFFF, 0xFFFF, cfg);
            b->run_frame(0xFFFF, 0xFFFF, cfg);
        }
        a->serialize_state(sa);
        b->serialize_state(sb);
        if (sa != sb) {
            std::printf("FAIL test_savestate: CV1000 machines diverged after restoring a state\n");
            return 1;
        }
    }

    std::printf("PASS test_savestate\n");
    return 0;
}
