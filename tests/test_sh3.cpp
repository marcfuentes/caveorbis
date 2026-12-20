#include "../src/core/cpu/sh3/sh3_state.hpp"
#include "../src/core/cpu/sh3/sh3_cache.hpp"
#include "../src/core/cpu/sh3/sh3_jit_x64.hpp"
#include <cstdio>
#include <cstring>

namespace {
struct TestBus {
    cave::u8 mem[1024]{};
    cave::Sh3Cache cache{};
    bool flushed = false;
};

cave::u8 r8(void* ctx, cave::u32 phys, bool unc, cave::u32& pen) {
    auto* b = static_cast<TestBus*>(ctx);
    if (!unc) b->cache.access(phys, false, pen); else pen = 4;
    return b->mem[phys & 1023];
}
cave::u16 r16(void* ctx, cave::u32 phys, bool unc, cave::u32& pen) {
    auto* b = static_cast<TestBus*>(ctx);
    if (!unc) b->cache.access(phys, false, pen); else pen = 4;
    const cave::u32 i = phys & 1022;
    return static_cast<cave::u16>((b->mem[i] << 8) | b->mem[i + 1]);
}
cave::u32 r32(void* ctx, cave::u32 phys, bool unc, cave::u32& pen) {
    return (static_cast<cave::u32>(r16(ctx, phys, unc, pen)) << 16) | r16(ctx, phys + 2, unc, pen);
}
void w8(void*, cave::u32, cave::u8, bool, cave::u32&) {}
void w16(void*, cave::u32, cave::u16, bool, cave::u32&) {}
void w32(void*, cave::u32, cave::u32, bool, cave::u32&) {}
void cflush(void* ctx, cave::u32 vaddr, cave::u32 val) {
    auto* b = static_cast<TestBus*>(ctx);
    b->cache.handle_memory_mapped_write(vaddr, val);
    b->flushed = true;
}
} // namespace

int run_sh3_tests() {
    TestBus bus{};
    // MOV #10, R1 (E10A); ADD #5, R1 (7105); MOV #3, R2 (E203); MUL.L R2, R1 (0127); STS MACL, R3 (031A)
    const cave::u16 prog[] = { 0xE10A, 0x7105, 0xE203, 0x0127, 0x031A, 0x0009 };
    for (int i = 0; i < 6; ++i) {
        bus.mem[i * 2] = static_cast<cave::u8>(prog[i] >> 8);
        bus.mem[i * 2 + 1] = static_cast<cave::u8>(prog[i] & 0xFF);
    }

    cave::Sh3State cpu{};
    cave::sh3_init(cpu);
    cpu.bus = { &bus, r8, r16, r32, w8, w16, w32, cflush };
    cpu.pc = 0x80000000u;

    // Test JIT lockstep verifier on the initial block (stops cleanly before MUL.L)
    cave::Sh3JitX64 jit;
    jit.init();
    if (!jit.verify_block_lockstep(cpu)) {
        std::printf("FAIL test_sh3: JIT lockstep mismatch\n");
        jit.shutdown();
        return 1;
    }
    jit.shutdown();

    // Execute full sequence in reference interpreter
    for (int i = 0; i < 5; ++i) cave::sh3_step(cpu);
    if (cpu.r[1] != 15 || cpu.r[3] != 45) {
        std::printf("FAIL test_sh3: expected R1=15, R3=45, got R1=%u, R3=%u\n", cpu.r[1], cpu.r[3]);
        return 1;
    }

    if (!cave::Sh3Cache::is_uncached_region(0xAC000000u) ||
        cave::Sh3Cache::is_uncached_region(0x8C000000u)) {
        std::printf("FAIL test_sh3: P1/P2 uncached region check failed\n");
        return 1;
    }

    // Test extended SH-3 opcodes (M1): SETT, CLRT, SHAR, ROTCL, XTRCT, ADDV, SUBV, NEGC, DIV0S/DIV1, CLRMAC, LDC.L/STC.L, TRAPA
    {
        TestBus bus2{};
        cave::Sh3State c2{};
        cave::sh3_init(c2);
        c2.bus = { &bus2,
            [](void* ctx, cave::u32 phys, bool, cave::u32&) -> cave::u8 { return static_cast<TestBus*>(ctx)->mem[phys & 1023]; },
            [](void* ctx, cave::u32 phys, bool, cave::u32&) -> cave::u16 {
                auto* b = static_cast<TestBus*>(ctx);
                const cave::u32 i = phys & 1022;
                return static_cast<cave::u16>((b->mem[i] << 8) | b->mem[i + 1]);
            },
            [](void* ctx, cave::u32 phys, bool, cave::u32&) -> cave::u32 {
                auto* b = static_cast<TestBus*>(ctx);
                const cave::u32 i = phys & 1020;
                return (static_cast<cave::u32>(b->mem[i]) << 24) | (static_cast<cave::u32>(b->mem[i + 1]) << 16) |
                       (static_cast<cave::u32>(b->mem[i + 2]) << 8) | b->mem[i + 3];
            },
            [](void* ctx, cave::u32 phys, cave::u8 v, bool, cave::u32&) { static_cast<TestBus*>(ctx)->mem[phys & 1023] = v; },
            [](void* ctx, cave::u32 phys, cave::u16 v, bool, cave::u32&) {
                auto* b = static_cast<TestBus*>(ctx);
                b->mem[phys & 1022] = static_cast<cave::u8>(v >> 8);
                b->mem[(phys & 1022) + 1] = static_cast<cave::u8>(v & 0xFF);
            },
            [](void* ctx, cave::u32 phys, cave::u32 v, bool, cave::u32&) {
                auto* b = static_cast<TestBus*>(ctx);
                const cave::u32 i = phys & 1020;
                b->mem[i] = static_cast<cave::u8>(v >> 24);
                b->mem[i + 1] = static_cast<cave::u8>((v >> 16) & 0xFF);
                b->mem[i + 2] = static_cast<cave::u8>((v >> 8) & 0xFF);
                b->mem[i + 3] = static_cast<cave::u8>(v & 0xFF);
            },
            cflush
        };
        c2.pc = 0x80000000u;
        // SETT (0018), ROTCL R1 (4124), SHAR R1 (4121), XTRCT R2,R3 (232D), CLRT (0008), CLRMAC (0028)
        const cave::u16 ops2[] = { 0x0018, 0x4124, 0x4121, 0x232D, 0x0008, 0x0028 };
        for (int i = 0; i < 6; ++i) {
            bus2.mem[i * 2] = static_cast<cave::u8>(ops2[i] >> 8);
            bus2.mem[i * 2 + 1] = static_cast<cave::u8>(ops2[i] & 0xFF);
        }
        c2.r[1] = 0x00000002u;
        c2.r[2] = 0xAABBCCDDu;
        c2.r[3] = 0x11223344u;
        c2.mach = 0x1234; c2.macl = 0x5678;
        for (int i = 0; i < 6; ++i) cave::sh3_step(c2);
        // SETT -> T=1; ROTCL R1 -> R1=5, T=0; SHAR R1 -> R1=2, T=1; XTRCT R2,R3 -> R3=0xCCDD1122; CLRT -> T=0; CLRMAC -> 0
        if (c2.r[1] != 2u || c2.r[3] != 0xCCDD1122u || (c2.sr & cave::Sh3State::kSrT) != 0 || c2.mach != 0 || c2.macl != 0) {
            std::printf("FAIL test_sh3: extended opcodes mismatch (R1=%u R3=0x%08X SR=0x%08X)\n", c2.r[1], c2.r[3], c2.sr);
            return 1;
        }

        // Test DIV0U + DIV1: 15 / 3 = 5
        // DIV0U (0019), DIV1 R4, R5 (3544)
        c2.r[4] = 3u << 16; // divisor in upper 16 bits for 16-step division
        c2.r[5] = 15u;
        bus2.mem[12] = 0x00; bus2.mem[13] = 0x19; // DIV0U
        bus2.mem[14] = 0x35; bus2.mem[15] = 0x44; // DIV1 R4, R5
        bus2.mem[16] = 0x45; bus2.mem[17] = 0x24; // ROTCL R5
        cave::sh3_step(c2); // DIV0U
        for (int step = 0; step < 16; ++step) {
            c2.pc = 0x8000000Eu;
            cave::sh3_step(c2);
        }
        c2.pc = 0x80000010u;
        cave::sh3_step(c2); // ROTCL R5
        const cave::u32 quot = (c2.r[5] & 0xFFFFu);
        if (quot != 5u) {
            std::printf("FAIL test_sh3: DIV1 15/3 unexpected quotient %u (R5=0x%08X)\n", quot, c2.r[5]);
            return 1;
        }

        // Test STC.L GBR, @-R6 (4613) and LDC.L @R6+, VBR (4627) and TAS.B @R7 (471B)
        c2.r[6] = 0x80000200u;
        c2.gbr = 0xCAFEBABEu;
        c2.r[7] = 0x80000210u;
        bus2.mem[0x210] = 0x00;
        const cave::u16 ops3[] = { 0x4613, 0x4627, 0x471B };
        for (int i = 0; i < 3; ++i) {
            bus2.mem[18 + i * 2] = static_cast<cave::u8>(ops3[i] >> 8);
            bus2.mem[18 + i * 2 + 1] = static_cast<cave::u8>(ops3[i] & 0xFF);
        }
        c2.pc = 0x80000012u;
        cave::sh3_step(c2); // STC.L GBR, @-R6
        cave::sh3_step(c2); // LDC.L @R6+, VBR
        cave::sh3_step(c2); // TAS.B @R7
        if (c2.vbr != 0xCAFEBABEu || bus2.mem[0x210] != 0x80 || !(c2.sr & cave::Sh3State::kSrT)) {
            std::printf("FAIL test_sh3: STC.L/LDC.L/TAS.B failed\n");
            return 1;
        }
    }

    // Test single-port cache contention (ifetch + data access on same cycle)
    {
        cave::Sh3Cache cache;
        cache.reset();
        cave::u32 pen1 = 0, pen2 = 0;
        cache.access_ifetch(0x8C000000u, 100, 0x0AAAu, 0xFFFFu, pen1);
        const bool hit = cache.access(0x0C000100u, false, pen2, 100, 0x0AAAu, 0xFFFFu);
        (void)hit;
        if (pen2 == 0) {
            std::printf("FAIL test_sh3: expected cache miss/port contention penalty\n");
            return 1;
        }
        // Hit on same cycle should incur 1 cycle single-port stall
        cave::u32 pen_hit_same = 0, pen_hit_diff = 0;
        cache.access(0x0C000000u, false, pen_hit_same, 100, 0x0AAAu, 0xFFFFu);
        cache.access(0x0C000000u, false, pen_hit_diff, 102, 0x0AAAu, 0xFFFFu);
        if (pen_hit_same != 1 || pen_hit_diff != 0) {
            std::printf("FAIL test_sh3: single-port collision expected 1 vs 0, got %u vs %u\n",
                        pen_hit_same, pen_hit_diff);
            return 1;
        }
    }
    std::printf("PASS test_sh3\n");
    return 0;
}
