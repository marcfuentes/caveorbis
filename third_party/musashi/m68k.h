#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t d[8];
    uint32_t a[8];
    uint32_t pc;
    uint16_t sr;
    uint32_t usp;
    uint32_t ssp;
    int32_t  cycles;
    uint8_t  pending_irq;
    uint8_t  stopped;

    uint8_t  (*read8)(void* ctx, uint32_t addr);
    uint16_t (*read16)(void* ctx, uint32_t addr);
    uint32_t (*read32)(void* ctx, uint32_t addr);
    void     (*write8)(void* ctx, uint32_t addr, uint8_t val);
    void     (*write16)(void* ctx, uint32_t addr, uint16_t val);
    void     (*write32)(void* ctx, uint32_t addr, uint32_t val);
    void*    ctx;
} m68k_state_t;

void m68k_init(m68k_state_t* cpu);
void m68k_pulse_reset(m68k_state_t* cpu);
void m68k_set_irq(m68k_state_t* cpu, uint8_t level);
int32_t m68k_execute(m68k_state_t* cpu, int32_t cycles);

#ifdef __cplusplus
}
#endif
