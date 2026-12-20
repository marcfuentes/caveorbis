#include "z80.h"
#include <string.h>

static inline uint8_t rd8(z80_state_t* z, uint16_t a) {
    return z->read_mem ? z->read_mem(z->ctx, a) : 0xFF;
}
static inline void wr8(z80_state_t* z, uint16_t a, uint8_t v) {
    if (z->write_mem) z->write_mem(z->ctx, a, v);
}
static inline uint16_t rd16(z80_state_t* z, uint16_t a) {
    return (uint16_t)(rd8(z, a) | ((uint16_t)rd8(z, (uint16_t)(a + 1)) << 8));
}
static inline void push16(z80_state_t* z, uint16_t v) {
    z->sp -= 2;
    wr8(z, z->sp, (uint8_t)(v & 0xFF));
    wr8(z, (uint16_t)(z->sp + 1), (uint8_t)(v >> 8));
}
static inline uint16_t pop16(z80_state_t* z) {
    uint16_t v = rd16(z, z->sp);
    z->sp += 2;
    return v;
}

void z80_init(z80_state_t* z) {
    memset(z, 0, sizeof(*z));
}

void z80_reset(z80_state_t* z) {
    z->pc = 0;
    z->sp = 0xFFFF;
    z->iff1 = 0;
    z->iff2 = 0;
    z->im = 0;
    z->halted = 0;
}

void z80_irq(z80_state_t* z, uint8_t vector) {
    (void)vector;
    if (z->iff1) {
        z->halted = 0;
        z->iff1 = 0;
        push16(z, z->pc);
        z->pc = 0x0038;
    }
}

int32_t z80_execute(z80_state_t* z, int32_t cycles) {
    z->cycles = cycles;
    while (z->cycles > 0 && !z->halted) {
        uint8_t op = rd8(z, z->pc++);
        int32_t cost = 4;
        uint8_t a = (uint8_t)(z->af >> 8);
        uint8_t f = (uint8_t)(z->af & 0xFF);

        switch (op) {
            case 0x00: cost = 4; break; // NOP
            case 0x01: z->bc = rd16(z, z->pc); z->pc += 2; cost = 10; break;
            case 0x11: z->de = rd16(z, z->pc); z->pc += 2; cost = 10; break;
            case 0x21: z->hl = rd16(z, z->pc); z->pc += 2; cost = 10; break;
            case 0x31: z->sp = rd16(z, z->pc); z->pc += 2; cost = 10; break;
            case 0x3E: a = rd8(z, z->pc++); cost = 7; break; // LD A, n
            case 0x06: z->bc = (uint16_t)((z->bc & 0x00FFu) | ((uint16_t)rd8(z, z->pc++) << 8)); cost = 7; break;
            case 0x0E: z->bc = (uint16_t)((z->bc & 0xFF00u) | rd8(z, z->pc++)); cost = 7; break;
            case 0x32: { uint16_t addr = rd16(z, z->pc); z->pc += 2; wr8(z, addr, a); cost = 13; break; }
            case 0x3A: { uint16_t addr = rd16(z, z->pc); z->pc += 2; a = rd8(z, addr); cost = 13; break; }
            case 0x76: z->halted = 1; cost = 4; break; // HALT
            case 0x77: wr8(z, z->hl, a); cost = 7; break; // LD (HL), A
            case 0x7E: a = rd8(z, z->hl); cost = 7; break; // LD A, (HL)
            case 0xAF: a = 0; f = 0x40; cost = 4; break; // XOR A
            case 0xC6: { // ADD A, n
                uint8_t n = rd8(z, z->pc++);
                uint16_t res = (uint16_t)a + n;
                a = (uint8_t)res;
                f = (a == 0 ? 0x40 : 0) | (a & 0x80) | (res > 0xFF ? 1 : 0);
                cost = 7;
                break;
            }
            case 0xD6: { // SUB n
                uint8_t n = rd8(z, z->pc++);
                int16_t res = (int16_t)a - n;
                a = (uint8_t)res;
                f = (a == 0 ? 0x40 : 0) | (a & 0x80) | (res < 0 ? 1 : 0) | 2;
                cost = 7;
                break;
            }
            case 0xC3: z->pc = rd16(z, z->pc); cost = 10; break; // JP nn
            case 0xC2: { uint16_t t = rd16(z, z->pc); z->pc += 2; if (!(f & 0x40)) z->pc = t; cost = 10; break; }
            case 0xCA: { uint16_t t = rd16(z, z->pc); z->pc += 2; if (f & 0x40) z->pc = t; cost = 10; break; }
            case 0x18: { int8_t d = (int8_t)rd8(z, z->pc++); z->pc = (uint16_t)(z->pc + d); cost = 12; break; }
            case 0xCD: { uint16_t t = rd16(z, z->pc); z->pc += 2; push16(z, z->pc); z->pc = t; cost = 17; break; }
            case 0xC9: z->pc = pop16(z); cost = 10; break; // RET
            case 0xC5: push16(z, z->bc); cost = 11; break;
            case 0xC1: z->bc = pop16(z); cost = 10; break;
            case 0xF5: push16(z, (uint16_t)((a << 8) | f)); cost = 11; break;
            case 0xF1: { uint16_t v = pop16(z); a = (uint8_t)(v >> 8); f = (uint8_t)(v & 0xFF); cost = 10; break; }
            case 0xF3: z->iff1 = z->iff2 = 0; cost = 4; break; // DI
            case 0xFB: z->iff1 = z->iff2 = 1; cost = 4; break; // EI
            case 0xD3: { uint8_t port = rd8(z, z->pc++); if (z->write_io) z->write_io(z->ctx, port, a); cost = 11; break; }
            case 0xDB: { uint8_t port = rd8(z, z->pc++); a = z->read_io ? z->read_io(z->ctx, port) : 0xFF; cost = 11; break; }
            default: cost = 4; break;
        }
        z->af = (uint16_t)(((uint16_t)a << 8) | f);
        z->cycles -= cost;
    }
    return cycles - z->cycles;
}
