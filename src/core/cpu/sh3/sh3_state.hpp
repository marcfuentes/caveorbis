#pragma once

#include "../../common/types.hpp"

namespace cave {

struct Sh3BusInterface {
    void* ctx = nullptr;
    u8  (*read8)(void* ctx, u32 phys_addr, bool uncached, u32& penalty_cycles) = nullptr;
    u16 (*read16)(void* ctx, u32 phys_addr, bool uncached, u32& penalty_cycles) = nullptr;
    u32 (*read32)(void* ctx, u32 phys_addr, bool uncached, u32& penalty_cycles) = nullptr;
    void (*write8)(void* ctx, u32 phys_addr, u8 val, bool uncached, u32& penalty_cycles) = nullptr;
    void (*write16)(void* ctx, u32 phys_addr, u16 val, bool uncached, u32& penalty_cycles) = nullptr;
    void (*write32)(void* ctx, u32 phys_addr, u32 val, bool uncached, u32& penalty_cycles) = nullptr;
    void (*cache_flush)(void* ctx, u32 vaddr, u32 val) = nullptr;
    u32  (*ifetch_penalty)(void* ctx, u32 vaddr, u64 cycle) = nullptr;
};

struct alignas(64) Sh3State {
    static constexpr u32 kSrT  = 0x00000001u;
    static constexpr u32 kSrS  = 0x00000002u;
    static constexpr u32 kSrQ  = 0x00000100u;
    static constexpr u32 kSrM  = 0x00000200u;
    static constexpr u32 kSrRb = 0x20000000u;
    static constexpr u32 kSrBl = 0x10000000u;
    static constexpr u32 kSrMd = 0x40000000u;

    u32 r[16]{};
    u32 r_bank[8]{}; // Alternate R0..R7 bank
    u32 sr = 0x700000F0u;
    u32 ssr = 0;
    u32 spc = 0;
    u32 gbr = 0;
    u32 vbr = 0;
    u32 mach = 0;
    u32 macl = 0;
    u32 pr = 0;
    u32 pc = 0;
    u32 tra = 0;

    // Control / Cache / Wait Control Registers
    u32 ccr = 0;
    u32 wcr1 = 0x0AAAu;
    u32 wcr2 = 0xFFFFu;

    s64 cycles_remaining = 0;
    u64 total_cycles = 0;
    u32 pending_irq = 0;
    bool sleeping = false;
    bool in_delay_slot = false;

    Sh3BusInterface bus{};
};

void sh3_init(Sh3State& cpu);
void sh3_reset(Sh3State& cpu);
void sh3_set_sr(Sh3State& cpu, u32 new_sr);
void sh3_raise_irq(Sh3State& cpu, u32 vec);
u32  sh3_step(Sh3State& cpu);
void sh3_execute(Sh3State& cpu, s64 cycles);

} // namespace cave
