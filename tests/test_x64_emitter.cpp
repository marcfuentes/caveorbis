#include "../src/core/cpu/sh3/x64_emitter.hpp"
#include <cstdio>

int run_x64_emitter_tests() {
    cave::u8 buf[64]{};
    cave::X64Emitter em;
    em.reset(buf, sizeof(buf));

    // Emit: movbe eax, [rbp + 0x10]; ret
    em.movbe_r32_mem(cave::X64Reg::RAX, cave::X64Reg::RBP, 0x10);
    em.ret();

    // Expect: 0F 38 F0 85 10 00 00 00 C3
    if (em.size() != 9 || buf[0] != 0x0F || buf[1] != 0x38 || buf[2] != 0xF0 || buf[8] != 0xC3) {
        std::printf("FAIL test_x64_emitter: unexpected MOVBE encoding (size=%zu)\n", em.size());
        return 1;
    }
    std::printf("PASS test_x64_emitter\n");
    return 0;
}
