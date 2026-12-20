#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t af, bc, de, hl, ix, iy, sp, pc;
    uint16_t af2, bc2, de2, hl2;
    uint8_t  i, r, iff1, iff2, im, halted;
    int32_t  cycles;
    uint8_t (*read_mem)(void* ctx, uint16_t addr);
    void    (*write_mem)(void* ctx, uint16_t addr, uint8_t val);
    uint8_t (*read_io)(void* ctx, uint16_t port);
    void    (*write_io)(void* ctx, uint16_t port, uint8_t val);
    void* ctx;
} z80_state_t;

void z80_init(z80_state_t* z);
void z80_reset(z80_state_t* z);
void z80_irq(z80_state_t* z, uint8_t vector);
int32_t z80_execute(z80_state_t* z, int32_t cycles);

#ifdef __cplusplus
}
#endif
