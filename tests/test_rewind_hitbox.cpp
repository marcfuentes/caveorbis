#include "../src/core/common/rewind_buffer.hpp"
#include "../src/ui/hitbox_overlay.hpp"
#include "test_support.hpp"
#include <memory>
#include <cstdio>
#include <vector>

int run_rewind_hitbox_tests() {
    // 1. Test RAM RewindBuffer with Cv1kMachine
    {
        auto m = std::make_unique<cave::testing::CounterMachine>();
        cave::MachineConfig cfg{};

        cave::RewindBuffer rewind;
        rewind.init(120, m->state_size() + 4096);

        for (int i = 0; i < 10; ++i) {
            m->run_frame(0xFFFF, 0xFFFF, cfg);
            if (!rewind.push(*m)) {
                std::printf("FAIL test_rewind_hitbox: rewind.push failed at frame %d\n", i);
                return 1;
            }
        }
        if (rewind.count() != 10) {
            std::printf("FAIL test_rewind_hitbox: expected count=10, got %zu\n", rewind.count());
            return 1;
        }
        for (int i = 0; i < 5; ++i) {
            if (!rewind.pop(*m)) {
                std::printf("FAIL test_rewind_hitbox: rewind.pop failed at step %d\n", i);
                return 1;
            }
        }
        if (m->counter != 6) { // ten states pushed (1..10); five pops leave the state of the 6th push
            std::printf("FAIL test_rewind_hitbox: expected counter=6 after rewinding, got %llu\n", static_cast<unsigned long long>(m->counter));
            return 1;
        }
        if (rewind.count() != 5) {
            std::printf("FAIL test_rewind_hitbox: expected count=5 after pop, got %zu\n", rewind.count());
            return 1;
        }
    }

    // 2. Test HitboxOverlay extraction & RGB555 drawing
    {
        const cave::GameHitboxTable* tbl = cave::HitboxOverlay::find_table("mushisam");
        if (!tbl) {
            std::printf("FAIL test_rewind_hitbox: missing hitbox table for mushisam\n");
            return 1;
        }
        std::vector<cave::u8> ram(0x30000, 0);
        // Player at (160, 200)
        ram[tbl->player_x_ofs] = 0x00; ram[tbl->player_x_ofs + 1] = 160;
        ram[tbl->player_y_ofs] = 0x00; ram[tbl->player_y_ofs + 1] = 200;
        // 1 active bullet at (100, 120)
        ram[tbl->bullet_base_ofs] = 0x00; ram[tbl->bullet_base_ofs + 1] = 0x01;
        ram[tbl->bullet_base_ofs + 2] = 0x00; ram[tbl->bullet_base_ofs + 3] = 100;
        ram[tbl->bullet_base_ofs + 4] = 0x00; ram[tbl->bullet_base_ofs + 5] = 120;

        std::vector<cave::HitboxRect> rects;
        cave::HitboxOverlay::extract_from_ram(*tbl, ram.data(), ram.size(), rects);
        if (rects.size() != 2) {
            std::printf("FAIL test_rewind_hitbox: expected 2 hitbox rects, got %zu\n", rects.size());
            return 1;
        }

        std::vector<cave::u16> fb(320 * 240, 0);
        cave::HitboxOverlay::draw_rgb555(fb.data(), 320, 240, rects);
        // Player box top-left corner at (158, 198) should be bright green (0x03E0)
        if (fb[198 * 320 + 158] != 0x03E0u || fb[118 * 320 + 98] != 0x7C00u) {
            std::printf("FAIL test_rewind_hitbox: hitbox overlay pixel colors mismatch\n");
            return 1;
        }
    }

    std::printf("PASS test_rewind_hitbox\n");
    return 0;
}
