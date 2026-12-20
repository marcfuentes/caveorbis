#pragma once

#include "sh3_state.hpp"
#include "sh3_cache.hpp"
#include <algorithm>
#include <cstddef>

namespace cave {

using Sh3AotBlockFn = void (*)(Sh3State& cpu);

struct Sh3AotEntry {
    u32 pc;
    Sh3AotBlockFn fn;
};

struct Sh3AotTable {
    const Sh3AotEntry* entries = nullptr;
    std::size_t count = 0;

    Sh3AotBlockFn lookup(u32 pc) const {
        if (!entries || count == 0) return nullptr;
        std::size_t lo = 0;
        std::size_t hi = count;
        while (lo < hi) {
            const std::size_t mid = lo + (hi - lo) / 2;
            const u32 mpc = entries[mid].pc;
            if (mpc == pc) return entries[mid].fn;
            if (mpc < pc) lo = mid + 1;
            else hi = mid;
        }
        return nullptr;
    }
};

// Inline memory helpers for LLVM (-march=btver2 -mmovbe)
inline u8 aot_read8(Sh3State& c, u32 vaddr, u32& pen) {
    u32 p = 0;
    const u8 v = c.bus.read8(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), Sh3Cache::is_uncached_region(vaddr), p);
    pen += p;
    return v;
}

inline u16 aot_read16(Sh3State& c, u32 vaddr, u32& pen) {
    u32 p = 0;
    const u16 v = c.bus.read16(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), Sh3Cache::is_uncached_region(vaddr), p);
    pen += p;
    return v;
}

inline u32 aot_read32(Sh3State& c, u32 vaddr, u32& pen) {
    u32 p = 0;
    const u32 v = c.bus.read32(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), Sh3Cache::is_uncached_region(vaddr), p);
    pen += p;
    return v;
}

inline u32 aot_read32_p1(Sh3State& c, u32 vaddr, u32& pen) {
    u32 p = 0;
    const u32 v = c.bus.read32(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), false, p);
    pen += p;
    return v;
}

inline u32 aot_read32_p2(Sh3State& c, u32 vaddr, u32& pen) {
    u32 p = 0;
    const u32 v = c.bus.read32(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), true, p);
    pen += p;
    return v;
}

inline void aot_write8_io(Sh3State& c, u32 vaddr, u8 val, u32& pen) {
    u32 p = 0;
    c.bus.write8(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), val, Sh3Cache::is_uncached_region(vaddr), p);
    pen += p;
}

inline void aot_write16_io(Sh3State& c, u32 vaddr, u16 val, u32& pen) {
    u32 p = 0;
    c.bus.write16(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), val, Sh3Cache::is_uncached_region(vaddr), p);
    pen += p;
}

inline void aot_write32_io(Sh3State& c, u32 vaddr, u32 val, u32& pen) {
    if (vaddr >= 0xF0000000u && vaddr <= 0xF0FFFFFFu) {
        if (c.bus.cache_flush) c.bus.cache_flush(c.bus.ctx, vaddr, val);
        pen += 2;
        return;
    }
    u32 p = 0;
    c.bus.write32(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), val, Sh3Cache::is_uncached_region(vaddr), p);
    pen += p;
}

inline u32 aot_ifetch_pen(Sh3State& c, u32 vaddr) {
    return c.bus.ifetch_penalty ? c.bus.ifetch_penalty(c.bus.ctx, vaddr, c.total_cycles) : 0u;
}

inline void aot_set_t(Sh3State& c, bool cond) {
    if (cond) c.sr |= Sh3State::kSrT;
    else c.sr &= ~Sh3State::kSrT;
}

inline s32 aot_sext8(u32 v) { return static_cast<s32>(static_cast<s8>(v & 0xFFu)); }

// Execute using AOT table with automatic fallback to sh3_step() for unanalyzed / dynamic PCs
inline void sh3_aot_execute(Sh3State& cpu, const Sh3AotTable& table, s64 cycles) {
    cpu.cycles_remaining = cycles;
    while (cpu.cycles_remaining > 0) {
        if (cpu.pending_irq != 0 && !(cpu.sr & Sh3State::kSrBl)) {
            cpu.ssr = cpu.sr;
            cpu.spc = cpu.pc;
            sh3_set_sr(cpu, cpu.sr | Sh3State::kSrMd | Sh3State::kSrBl | Sh3State::kSrRb);
            cpu.pc = cpu.vbr + 0x600u;
            cpu.pending_irq = 0;
            cpu.sleeping = false;
            cpu.cycles_remaining -= 8;
            cpu.total_cycles += 8;
            continue;
        }
        if (Sh3AotBlockFn fn = table.lookup(cpu.pc)) {
            fn(cpu);
        } else {
            sh3_step(cpu);
        }
    }
}

} // namespace cave
