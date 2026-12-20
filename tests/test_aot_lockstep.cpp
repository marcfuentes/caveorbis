#include "../src/core/cpu/sh3/sh3_aot_runtime.hpp"
#include "../src/core/cpu/sh3/sh3_state.hpp"
#include "../src/core/cpu/sh3/sh3_cache.hpp"
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

struct LockstepBus {
    cave::u8 rom[256]{};
    cave::u8 sdram[256]{};
    cave::Sh3Cache cache{};
};

cave::u8 ls_r8(void* ctx, cave::u32 phys, bool unc, cave::u32& pen) {
    auto* b = static_cast<LockstepBus*>(ctx);
    if (!unc) b->cache.access(phys, false, pen); else pen = 4;
    if (phys < sizeof(b->rom)) return b->rom[phys];
    if (phys >= 0x0C000000u && phys < 0x0C000100u) return b->sdram[phys - 0x0C000000u];
    return 0;
}

cave::u16 ls_r16(void* ctx, cave::u32 phys, bool unc, cave::u32& pen) {
    auto* b = static_cast<LockstepBus*>(ctx);
    if (!unc) b->cache.access(phys, false, pen); else pen = 4;
    if (phys + 1 < sizeof(b->rom)) return static_cast<cave::u16>((b->rom[phys] << 8) | b->rom[phys + 1]);
    if (phys >= 0x0C000000u && phys + 1 < 0x0C000100u) {
        const cave::u32 o = phys - 0x0C000000u;
        return static_cast<cave::u16>((b->sdram[o] << 8) | b->sdram[o + 1]);
    }
    return 0;
}

cave::u32 ls_r32(void* ctx, cave::u32 phys, bool unc, cave::u32& pen) {
    auto* b = static_cast<LockstepBus*>(ctx);
    if (!unc) b->cache.access(phys, false, pen); else pen = 6;
    if (phys + 3 < sizeof(b->rom)) {
        return (static_cast<cave::u32>(b->rom[phys]) << 24) | (static_cast<cave::u32>(b->rom[phys + 1]) << 16) |
               (static_cast<cave::u32>(b->rom[phys + 2]) << 8) | b->rom[phys + 3];
    }
    if (phys >= 0x0C000000u && phys + 3 < 0x0C000100u) {
        const cave::u32 o = phys - 0x0C000000u;
        return (static_cast<cave::u32>(b->sdram[o]) << 24) | (static_cast<cave::u32>(b->sdram[o + 1]) << 16) |
               (static_cast<cave::u32>(b->sdram[o + 2]) << 8) | b->sdram[o + 3];
    }
    return 0;
}

void ls_w8(void* ctx, cave::u32 phys, cave::u8 v, bool unc, cave::u32& pen) {
    auto* b = static_cast<LockstepBus*>(ctx);
    if (!unc) b->cache.access(phys, true, pen); else pen = 4;
    if (phys >= 0x0C000000u && phys < 0x0C000100u) b->sdram[phys - 0x0C000000u] = v;
}

void ls_w16(void* ctx, cave::u32 phys, cave::u16 v, bool unc, cave::u32& pen) {
    auto* b = static_cast<LockstepBus*>(ctx);
    if (!unc) b->cache.access(phys, true, pen); else pen = 4;
    if (phys >= 0x0C000000u && phys + 1 < 0x0C000100u) {
        const cave::u32 o = phys - 0x0C000000u;
        b->sdram[o] = static_cast<cave::u8>(v >> 8);
        b->sdram[o + 1] = static_cast<cave::u8>(v & 0xFF);
    }
}

void ls_w32(void* ctx, cave::u32 phys, cave::u32 v, bool unc, cave::u32& pen) {
    auto* b = static_cast<LockstepBus*>(ctx);
    if (!unc) b->cache.access(phys, true, pen); else pen = 6;
    if (phys >= 0x0C000000u && phys + 3 < 0x0C000100u) {
        const cave::u32 o = phys - 0x0C000000u;
        b->sdram[o] = static_cast<cave::u8>(v >> 24);
        b->sdram[o + 1] = static_cast<cave::u8>((v >> 16) & 0xFF);
        b->sdram[o + 2] = static_cast<cave::u8>((v >> 8) & 0xFF);
        b->sdram[o + 3] = static_cast<cave::u8>(v & 0xFF);
    }
}

// AOT-translated blocks matching the SH-3 test program below:
// 0x80000000: MOV.L @(0x1C, PC), R1 (D107 -> addr 0x80000020)
// 0x80000002: MOV.L @(0x1C, PC), R5 (D507 -> addr 0x80000024)
// 0x80000004: MOV #5, R3            (E305)
// 0x80000006: BSR 0x80000010        (B003) ; target = 0x8000000A + 6 = 0x80000010
// 0x80000008: MOV #0, R2            (E200) ; delay slot
// 0x8000000A: MOV.L R2, @R5         (2522)
// 0x8000000C: BRA 0x8000000C        (AFFE) ; infinite idle loop
// 0x8000000E: NOP                   (0009) ; delay slot
// 0x80000010: ADD #3, R2            (7203)
// 0x80000012: DT R3                 (4310)
// 0x80000014: BF 0x80000010         (8BFC) ; target = 0x80000018 - 8 = 0x80000010
// 0x80000016: MUL.L R1, R2          (0217)
// 0x80000018: RTS                   (000B)
// 0x8000001A: STS MACL, R4          (041A) ; delay slot

void aot_blk_80000000(cave::Sh3State& cpu) {
    cave::u32 pen = 0;
    pen += cave::aot_ifetch_pen(cpu, 0x80000000u);
    (void)cave::aot_read16(cpu, 0x80000000u, pen);
    cpu.r[1] = cave::aot_read32(cpu, 0x80000020u, pen);

    pen += cave::aot_ifetch_pen(cpu, 0x80000002u);
    (void)cave::aot_read16(cpu, 0x80000002u, pen);
    cpu.r[5] = cave::aot_read32(cpu, 0x80000024u, pen);

    pen += cave::aot_ifetch_pen(cpu, 0x80000004u);
    (void)cave::aot_read16(cpu, 0x80000004u, pen);
    cpu.r[3] = 5u;

    pen += cave::aot_ifetch_pen(cpu, 0x80000006u);
    (void)cave::aot_read16(cpu, 0x80000006u, pen);
    cpu.pr = 0x8000000Au;
    pen += cave::aot_ifetch_pen(cpu, 0x80000008u);
    (void)cave::aot_read16(cpu, 0x80000008u, pen);
    cpu.r[2] = 0u;
    cpu.pc = 0x80000010u;
    cpu.cycles_remaining -= (6u + pen);
    cpu.total_cycles += (6u + pen);
}

void aot_blk_8000000a(cave::Sh3State& cpu) {
    cave::u32 pen = 0;
    pen += cave::aot_ifetch_pen(cpu, 0x8000000Au);
    (void)cave::aot_read16(cpu, 0x8000000Au, pen);
    cave::aot_write32_io(cpu, cpu.r[5], cpu.r[2], pen);
    cpu.pc = 0x8000000Cu;
    cpu.cycles_remaining -= (1u + pen);
    cpu.total_cycles += (1u + pen);
}

void aot_blk_8000000c(cave::Sh3State& cpu) {
    cave::u32 pen = 0;
    pen += cave::aot_ifetch_pen(cpu, 0x8000000Cu);
    (void)cave::aot_read16(cpu, 0x8000000Cu, pen);
    pen += cave::aot_ifetch_pen(cpu, 0x8000000Eu);
    (void)cave::aot_read16(cpu, 0x8000000Eu, pen);
    cpu.pc = 0x8000000Cu;
    cpu.cycles_remaining -= (3u + pen);
    cpu.total_cycles += (3u + pen);
}

void aot_blk_80000010(cave::Sh3State& cpu) {
    cave::u32 pen = 0;
    pen += cave::aot_ifetch_pen(cpu, 0x80000010u);
    (void)cave::aot_read16(cpu, 0x80000010u, pen);
    cpu.r[2] += 3u;

    pen += cave::aot_ifetch_pen(cpu, 0x80000012u);
    (void)cave::aot_read16(cpu, 0x80000012u, pen);
    cpu.r[3]--;
    cave::aot_set_t(cpu, cpu.r[3] == 0);

    pen += cave::aot_ifetch_pen(cpu, 0x80000014u);
    (void)cave::aot_read16(cpu, 0x80000014u, pen);
    if (!(cpu.sr & cave::Sh3State::kSrT)) {
        cpu.pc = 0x80000010u;
        cpu.cycles_remaining -= (5u + pen);
        cpu.total_cycles += (5u + pen);
    } else {
        cpu.pc = 0x80000016u;
        cpu.cycles_remaining -= (3u + pen);
        cpu.total_cycles += (3u + pen);
    }
}

void aot_blk_80000016(cave::Sh3State& cpu) {
    cave::u32 pen = 0;
    pen += cave::aot_ifetch_pen(cpu, 0x80000016u);
    (void)cave::aot_read16(cpu, 0x80000016u, pen);
    cpu.macl = cpu.r[2] * cpu.r[1];

    pen += cave::aot_ifetch_pen(cpu, 0x80000018u);
    (void)cave::aot_read16(cpu, 0x80000018u, pen);
    const cave::u32 target = cpu.pr;
    pen += cave::aot_ifetch_pen(cpu, 0x8000001Au);
    (void)cave::aot_read16(cpu, 0x8000001Au, pen);
    cpu.r[4] = cpu.macl;
    cpu.pc = target;
    cpu.cycles_remaining -= (6u + pen);
    cpu.total_cycles += (6u + pen);
}

const cave::Sh3AotEntry kLockstepEntries[] = {
    { 0x80000000u, &aot_blk_80000000 },
    { 0x8000000Au, &aot_blk_8000000a },
    { 0x8000000Cu, &aot_blk_8000000c },
    { 0x80000010u, &aot_blk_80000010 },
    { 0x80000016u, &aot_blk_80000016 },
};
const cave::Sh3AotTable kLockstepTable = { kLockstepEntries, 5 };

void write_be16(cave::u8* dst, cave::u16 v) {
    dst[0] = static_cast<cave::u8>(v >> 8);
    dst[1] = static_cast<cave::u8>(v & 0xFF);
}

void write_be32(cave::u8* dst, cave::u32 v) {
    dst[0] = static_cast<cave::u8>(v >> 24);
    dst[1] = static_cast<cave::u8>((v >> 16) & 0xFF);
    dst[2] = static_cast<cave::u8>((v >> 8) & 0xFF);
    dst[3] = static_cast<cave::u8>(v & 0xFF);
}

} // namespace

int run_aot_lockstep_tests() {
    LockstepBus bus_interp{};
    LockstepBus bus_aot{};

    const cave::u16 prog[] = {
        0xD107, 0xD508, 0xE305, 0xB003, 0xE200,
        0x2522, 0xAFFE, 0x0009,
        0x7203, 0x4310, 0x8BFC,
        0x0217, 0x000B, 0x041A
    };
    for (std::size_t i = 0; i < sizeof(prog) / sizeof(prog[0]); ++i) {
        write_be16(&bus_interp.rom[i * 2], prog[i]);
        write_be16(&bus_aot.rom[i * 2], prog[i]);
    }
    write_be32(&bus_interp.rom[0x20], 0x00000010u);
    write_be32(&bus_interp.rom[0x24], 0x8C000040u);
    write_be32(&bus_aot.rom[0x20], 0x00000010u);
    write_be32(&bus_aot.rom[0x24], 0x8C000040u);

    cave::Sh3State cpu_interp{};
    cave::Sh3State cpu_aot{};
    cave::sh3_init(cpu_interp);
    cave::sh3_init(cpu_aot);
    cpu_interp.bus = { &bus_interp, ls_r8, ls_r16, ls_r32, ls_w8, ls_w16, ls_w32, nullptr, nullptr };
    cpu_aot.bus = { &bus_aot, ls_r8, ls_r16, ls_r32, ls_w8, ls_w16, ls_w32, nullptr, nullptr };
    cpu_interp.pc = 0x80000000u;
    cpu_aot.pc = 0x80000000u;

    // Step AOT block by block, and step Interpreter until PC matches block exit
    for (int iter = 0; iter < 30; ++iter) {
        const cave::Sh3AotBlockFn fn = kLockstepTable.lookup(cpu_aot.pc);
        if (!fn) {
            std::printf("FAIL test_aot_lockstep: missing AOT block at PC=0x%08X\n", cpu_aot.pc);
            return 1;
        }
        cpu_aot.cycles_remaining = 1000;
        fn(cpu_aot);

        // Advance interpreter until it reaches cpu_aot.pc (or 1 step for self-loop)
        cpu_interp.cycles_remaining = 1000;
        int guard = 0;
        do {
            cave::sh3_step(cpu_interp);
            guard++;
        } while (cpu_interp.pc != cpu_aot.pc && guard < 16);

        if (cpu_interp.pc != cpu_aot.pc ||
            std::memcmp(cpu_interp.r, cpu_aot.r, sizeof(cpu_interp.r)) != 0 ||
            cpu_interp.sr != cpu_aot.sr ||
            cpu_interp.pr != cpu_aot.pr ||
            cpu_interp.mach != cpu_aot.mach ||
            cpu_interp.macl != cpu_aot.macl ||
            cpu_interp.total_cycles != cpu_aot.total_cycles ||
            std::memcmp(bus_interp.sdram, bus_aot.sdram, sizeof(bus_interp.sdram)) != 0) {
            std::printf("FAIL test_aot_lockstep: divergence at iter %d (PC 0x%08X vs 0x%08X, cycles %llu vs %llu)\n",
                        iter, cpu_interp.pc, cpu_aot.pc,
                        static_cast<unsigned long long>(cpu_interp.total_cycles),
                        static_cast<unsigned long long>(cpu_aot.total_cycles));
            return 1;
        }
    }

    if (cpu_aot.r[2] != 15u || cpu_aot.r[4] != 240u) {
        std::printf("FAIL test_aot_lockstep: unexpected final R2=%u R4=%u\n", cpu_aot.r[2], cpu_aot.r[4]);
        return 1;
    }

    // Also verify automatic fallback to sh3_step() for unanalyzed PC
    cave::Sh3State fb_cpu = cpu_interp;
    fb_cpu.pc = 0x8000000Eu; // NOP not in AOT table
    cave::sh3_aot_execute(fb_cpu, kLockstepTable, 1);
    if (fb_cpu.pc != 0x80000010u) {
        std::printf("FAIL test_aot_lockstep: fallback to sh3_step failed\n");
        return 1;
    }

    std::printf("PASS test_aot_lockstep\n");
    return 0;
}
