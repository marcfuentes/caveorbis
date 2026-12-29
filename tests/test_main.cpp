#include <cstdio>

int run_m68k_z80_tests();
int run_audio_drc_tests();
int run_savestate_tests();
int run_rewind_hitbox_tests();
int run_sh3_fast_blocks_tests();
int run_cv1k_blit_tests();
int run_ui_tests();

int main() {
    int failures = 0;
    failures += run_m68k_z80_tests();
    failures += run_audio_drc_tests();
    failures += run_savestate_tests();
    failures += run_rewind_hitbox_tests();
    failures += run_sh3_fast_blocks_tests();
    failures += run_cv1k_blit_tests();
    failures += run_ui_tests();

    if (failures == 0) {
        std::printf("[ALL TESTS PASSED]\n");
        return 0;
    }
    std::printf("[TESTS FAILED: %d]\n", failures);
    return 1;
}
