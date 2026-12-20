#pragma once
#include "../../common/types.hpp"

// Motorola 68000 interpreter (24-bit bus), with per-instance state serializable with memcpy.
struct m68k_state_t {
    cave::u32 d[8];
    cave::u32 a[8];          // a[7] = active stack pointer
    cave::u32 pc;
    cave::u16 sr;
    cave::u32 usp;           // user A7, valid in supervisor mode
    cave::u32 ssp;           // supervisor A7, valid in user mode
    cave::s32 cycles;        // cycles left in the current slice
    cave::s32 slice;         // cycles requested in the current slice
    cave::u8  pending_irq;   // one-shot IRQ: cleared when accepted
    cave::u8  irq_line;      // level IRQ: active until m68k_set_irq_line(cpu, 0)
    cave::u8  stopped;

    cave::u8  (*read8)(void* ctx, cave::u32 addr);
    cave::u16 (*read16)(void* ctx, cave::u32 addr);
    cave::u32 (*read32)(void* ctx, cave::u32 addr);
    void (*write8)(void* ctx, cave::u32 addr, cave::u8 val);
    void (*write16)(void* ctx, cave::u32 addr, cave::u16 val);
    void (*write32)(void* ctx, cave::u32 addr, cave::u32 val);
    void* ctx;
};

void m68k_init(m68k_state_t* cpu);
void m68k_pulse_reset(m68k_state_t* cpu);
void m68k_set_irq(m68k_state_t* cpu, cave::u8 level);
void m68k_set_irq_line(m68k_state_t* cpu, cave::u8 level);
// Returns the cycles used (may overrun by the last instruction)
cave::s32 m68k_execute(m68k_state_t* cpu, cave::s32 cycles);
inline cave::s32 m68k_cycles_into_slice(const m68k_state_t* cpu) { return cpu->slice - cpu->cycles; }
