#include "m68k.h"
#include <stdbool.h>
#include <string.h>

enum {
    SR_C = 0x0001,
    SR_V = 0x0002,
    SR_Z = 0x0004,
    SR_N = 0x0008,
    SR_X = 0x0010,
    SR_S = 0x2000
};

static inline uint16_t fetch16(m68k_state_t* c) {
    uint16_t v = c->read16(c->ctx, c->pc);
    c->pc += 2;
    return v;
}

static inline uint32_t fetch32(m68k_state_t* c) {
    uint32_t v = c->read32(c->ctx, c->pc);
    c->pc += 4;
    return v;
}

static inline void push32(m68k_state_t* c, uint32_t v) {
    c->a[7] -= 4;
    c->write32(c->ctx, c->a[7], v);
}

static inline void push16(m68k_state_t* c, uint16_t v) {
    c->a[7] -= 2;
    c->write16(c->ctx, c->a[7], v);
}

static inline uint32_t pop32(m68k_state_t* c) {
    uint32_t v = c->read32(c->ctx, c->a[7]);
    c->a[7] += 4;
    return v;
}

static inline uint16_t pop16(m68k_state_t* c) {
    uint16_t v = c->read16(c->ctx, c->a[7]);
    c->a[7] += 2;
    return v;
}

static inline void set_nz32(m68k_state_t* c, uint32_t v) {
    c->sr &= ~(SR_N | SR_Z | SR_V | SR_C);
    if (v == 0) c->sr |= SR_Z;
    if (v & 0x80000000u) c->sr |= SR_N;
}

static inline void set_nz16(m68k_state_t* c, uint16_t v) {
    c->sr &= ~(SR_N | SR_Z | SR_V | SR_C);
    if (v == 0) c->sr |= SR_Z;
    if (v & 0x8000u) c->sr |= SR_N;
}

static inline void set_nz8(m68k_state_t* c, uint8_t v) {
    c->sr &= ~(SR_N | SR_Z | SR_V | SR_C);
    if (v == 0) c->sr |= SR_Z;
    if (v & 0x80u) c->sr |= SR_N;
}

static inline uint32_t calc_ea(m68k_state_t* c, uint8_t mode, uint8_t reg, int size_bytes) {
    switch (mode) {
        case 2: return c->a[reg];
        case 3: {
            uint32_t addr = c->a[reg];
            c->a[reg] += (reg == 7 && size_bytes == 1) ? 2u : (uint32_t)size_bytes;
            return addr;
        }
        case 4: {
            c->a[reg] -= (reg == 7 && size_bytes == 1) ? 2u : (uint32_t)size_bytes;
            return c->a[reg];
        }
        case 5: {
            int16_t disp = (int16_t)fetch16(c);
            return (uint32_t)((int32_t)c->a[reg] + disp);
        }
        case 6: {
            uint16_t ext = fetch16(c);
            int8_t disp8 = (int8_t)(ext & 0xFF);
            uint32_t idx_reg = (ext >> 12) & 7;
            int32_t idx = (ext & 0x8000) ? (int32_t)c->a[idx_reg] : (int32_t)c->d[idx_reg];
            if (!(ext & 0x0800)) idx = (int16_t)(idx & 0xFFFF);
            return (uint32_t)((int32_t)c->a[reg] + disp8 + idx);
        }
        case 7:
            if (reg == 0) return (uint32_t)(int32_t)(int16_t)fetch16(c);
            if (reg == 1) return fetch32(c);
            if (reg == 2) {
                uint32_t base = c->pc;
                int16_t disp = (int16_t)fetch16(c);
                return (uint32_t)((int32_t)base + disp);
            }
            return 0;
        default:
            return 0;
    }
}

static uint32_t read_ea(m68k_state_t* c, uint8_t mode, uint8_t reg, int size_bytes, uint32_t* out_addr) {
    if (mode == 0) {
        if (size_bytes == 1) return c->d[reg] & 0xFFu;
        if (size_bytes == 2) return c->d[reg] & 0xFFFFu;
        return c->d[reg];
    }
    if (mode == 1) return c->a[reg];
    if (mode == 7 && reg == 4) {
        if (size_bytes == 4) return fetch32(c);
        uint16_t v = fetch16(c);
        return (size_bytes == 1) ? (v & 0xFFu) : v;
    }
    uint32_t addr = calc_ea(c, mode, reg, size_bytes);
    if (out_addr) *out_addr = addr;
    if (size_bytes == 1) return c->read8(c->ctx, addr);
    if (size_bytes == 2) return c->read16(c->ctx, addr);
    return c->read32(c->ctx, addr);
}

static void write_ea(m68k_state_t* c, uint8_t mode, uint8_t reg, int size_bytes, uint32_t val) {
    if (mode == 0) {
        if (size_bytes == 1) c->d[reg] = (c->d[reg] & 0xFFFFFF00u) | (val & 0xFFu);
        else if (size_bytes == 2) c->d[reg] = (c->d[reg] & 0xFFFF0000u) | (val & 0xFFFFu);
        else c->d[reg] = val;
        return;
    }
    if (mode == 1) {
        c->a[reg] = val;
        return;
    }
    uint32_t addr = calc_ea(c, mode, reg, size_bytes);
    if (size_bytes == 1) c->write8(c->ctx, addr, (uint8_t)val);
    else if (size_bytes == 2) c->write16(c->ctx, addr, (uint16_t)val);
    else c->write32(c->ctx, addr, val);
}

static bool eval_cond(const m68k_state_t* c, uint8_t cond) {
    const bool C = (c->sr & SR_C) != 0;
    const bool V = (c->sr & SR_V) != 0;
    const bool Z = (c->sr & SR_Z) != 0;
    const bool N = (c->sr & SR_N) != 0;
    switch (cond) {
        case 0x0: return true;
        case 0x1: return false;
        case 0x2: return !C && !Z;
        case 0x3: return C || Z;
        case 0x4: return !C;
        case 0x5: return C;
        case 0x6: return !Z;
        case 0x7: return Z;
        case 0x8: return !V;
        case 0x9: return V;
        case 0xA: return !N;
        case 0xB: return N;
        case 0xC: return N == V;
        case 0xD: return N != V;
        case 0xE: return !Z && (N == V);
        case 0xF: return Z || (N != V);
        default: return false;
    }
}

void m68k_init(m68k_state_t* cpu) {
    memset(cpu, 0, sizeof(*cpu));
    cpu->sr = 0x2700;
}

void m68k_pulse_reset(m68k_state_t* cpu) {
    cpu->sr = 0x2700;
    cpu->stopped = 0;
    cpu->pending_irq = 0;
    if (cpu->read32) {
        cpu->a[7] = cpu->read32(cpu->ctx, 0);
        cpu->pc = cpu->read32(cpu->ctx, 4);
    }
}

void m68k_set_irq(m68k_state_t* cpu, uint8_t level) {
    cpu->pending_irq = level & 7;
}

int32_t m68k_execute(m68k_state_t* cpu, int32_t cycles) {
    cpu->cycles = cycles;
    while (cpu->cycles > 0) {
        uint8_t mask = (uint8_t)((cpu->sr >> 8) & 7);
        if (cpu->pending_irq > mask || cpu->pending_irq == 7) {
            uint8_t lvl = cpu->pending_irq;
            cpu->pending_irq = 0;
            cpu->stopped = 0;
            uint16_t old_sr = cpu->sr;
            cpu->sr = (uint16_t)((cpu->sr | SR_S) & ~0x0700u) | ((uint16_t)lvl << 8);
            push32(cpu, cpu->pc);
            push16(cpu, old_sr);
            cpu->pc = cpu->read32(cpu->ctx, (24u + lvl) * 4u);
            cpu->cycles -= 44;
            continue;
        }
        if (cpu->stopped) {
            cpu->cycles = 0;
            break;
        }

        uint16_t op = fetch16(cpu);
        uint8_t group = (op >> 12) & 0xF;
        int32_t cost = 4;

        switch (group) {
            case 0x0: { // Bit ops (BTST/BCHG/BCLR/BSET) & Immediate ops (ORI/ANDI/SUBI/ADDI/EORI/CMPI)
                if ((op & 0x0100) != 0 || ((op >> 8) & 0xFF) == 0x08) {
                    uint8_t bit = (op & 0x0100) ? (uint8_t)cpu->d[(op >> 9) & 7] : (uint8_t)fetch16(cpu);
                    uint8_t mode = (op >> 3) & 7, reg = op & 7;
                    uint8_t btype = (op >> 6) & 3;
                    int sz = (mode == 0) ? 4 : 1;
                    uint32_t bit_mask = 1u << (bit & (sz == 4 ? 31 : 7));
                    uint32_t v = read_ea(cpu, mode, reg, sz, NULL);
                    if (v & bit_mask) cpu->sr &= ~SR_Z; else cpu->sr |= SR_Z;
                    if (btype == 1) write_ea(cpu, mode, reg, sz, v ^ bit_mask);
                    else if (btype == 2) write_ea(cpu, mode, reg, sz, v & ~bit_mask);
                    else if (btype == 3) write_ea(cpu, mode, reg, sz, v | bit_mask);
                    cost = 8;
                } else {
                    uint8_t sub = (op >> 9) & 7;
                    int sz = ((op >> 6) & 3) == 0 ? 1 : (((op >> 6) & 3) == 1 ? 2 : 4);
                    uint32_t imm = (sz == 4) ? fetch32(cpu) : (sz == 2 ? fetch16(cpu) : (fetch16(cpu) & 0xFFu));
                    uint8_t mode = (op >> 3) & 7, reg = op & 7;
                    uint32_t v = read_ea(cpu, mode, reg, sz, NULL);
                    uint32_t res = v;
                    if (sub == 0) res = v | imm;
                    else if (sub == 1) res = v & imm;
                    else if (sub == 2) res = v - imm;
                    else if (sub == 3) res = v + imm;
                    else if (sub == 5) res = v ^ imm;
                    else if (sub == 6) res = v - imm;
                    if (sub != 6) write_ea(cpu, mode, reg, sz, res);
                    if (sz == 1) set_nz8(cpu, (uint8_t)res);
                    else if (sz == 2) set_nz16(cpu, (uint16_t)res);
                    else set_nz32(cpu, res);
                    cost = 8;
                }
                break;
            }
            case 0x1: case 0x2: case 0x3: { // MOVE.B / MOVE.L / MOVE.W
                int sz = (group == 1) ? 1 : (group == 3 ? 2 : 4);
                uint8_t src_mode = (op >> 3) & 7, src_reg = op & 7;
                uint8_t dst_reg = (op >> 9) & 7, dst_mode = (op >> 6) & 7;
                uint32_t val = read_ea(cpu, src_mode, src_reg, sz, NULL);
                write_ea(cpu, dst_mode, dst_reg, sz, val);
                if (dst_mode != 1) {
                    if (sz == 1) set_nz8(cpu, (uint8_t)val);
                    else if (sz == 2) set_nz16(cpu, (uint16_t)val);
                    else set_nz32(cpu, val);
                }
                cost = (sz == 4) ? 8 : 4;
                break;
            }
            case 0x4: {
                if (op == 0x4E71) { // NOP
                    cost = 4;
                } else if (op == 0x4E75) { // RTS
                    cpu->pc = pop32(cpu);
                    cost = 16;
                } else if (op == 0x4E73) { // RTE
                    cpu->sr = pop16(cpu);
                    cpu->pc = pop32(cpu);
                    cost = 20;
                } else if ((op & 0xFFC0) == 0x4E80) { // JSR
                    uint32_t target = calc_ea(cpu, (op >> 3) & 7, op & 7, 4);
                    push32(cpu, cpu->pc);
                    cpu->pc = target;
                    cost = 16;
                } else if ((op & 0xFFC0) == 0x4EC0) { // JMP
                    cpu->pc = calc_ea(cpu, (op >> 3) & 7, op & 7, 4);
                    cost = 8;
                } else if ((op & 0xFFC0) == 0x4840 && ((op >> 3) & 7) != 0) { // PEA
                    uint32_t target = calc_ea(cpu, (op >> 3) & 7, op & 7, 4);
                    push32(cpu, target);
                    cost = 12;
                } else if ((op & 0xFFF0) == 0x4E40) { // TRAP #n
                    uint8_t vec = 32u + (op & 0xFu);
                    uint16_t old_sr = cpu->sr;
                    cpu->sr |= SR_S;
                    push32(cpu, cpu->pc);
                    push16(cpu, old_sr);
                    cpu->pc = cpu->read32(cpu->ctx, (uint32_t)vec * 4u);
                    cost = 34;
                } else if ((op & 0xFFC0) == 0x40C0) { // MOVE from SR
                    write_ea(cpu, (op >> 3) & 7, op & 7, 2, cpu->sr);
                    cost = 6;
                } else if ((op & 0xFFC0) == 0x44C0) { // MOVE to CCR
                    uint16_t v = (uint16_t)read_ea(cpu, (op >> 3) & 7, op & 7, 2, NULL);
                    cpu->sr = (cpu->sr & 0xFF00u) | (v & 0x001Fu);
                    cost = 12;
                } else if ((op & 0xFFC0) == 0x46C0) { // MOVE to SR
                    uint16_t v = (uint16_t)read_ea(cpu, (op >> 3) & 7, op & 7, 2, NULL);
                    cpu->sr = v;
                    cost = 12;
                } else if (op == 0x4E72) { // STOP #imm
                    cpu->sr = fetch16(cpu);
                    cpu->stopped = 1;
                    cost = 4;
                } else if ((op & 0xFFC0) == 0x4AC0) { // TAS
                    uint8_t mode = (op >> 3) & 7, reg = op & 7;
                    uint8_t v = (uint8_t)read_ea(cpu, mode, reg, 1, NULL);
                    set_nz8(cpu, v);
                    write_ea(cpu, mode, reg, 1, v | 0x80u);
                    cost = 14;
                } else if ((op & 0xF1C0) == 0x41C0) { // LEA
                    uint8_t reg = (op >> 9) & 7;
                    cpu->a[reg] = calc_ea(cpu, (op >> 3) & 7, op & 7, 4);
                    cost = 8;
                } else if ((op & 0xFF00) == 0x4200) { // CLR
                    int sz = ((op >> 6) & 3) == 0 ? 1 : (((op >> 6) & 3) == 1 ? 2 : 4);
                    write_ea(cpu, (op >> 3) & 7, op & 7, sz, 0);
                    cpu->sr = (cpu->sr & ~(SR_N | SR_V | SR_C)) | SR_Z;
                    cost = 6;
                } else if ((op & 0xFF00) == 0x4400 || (op & 0xFF00) == 0x4600 || (op & 0xFF00) == 0x4A00) { // NEG / NOT / TST
                    int sz = ((op >> 6) & 3) == 0 ? 1 : (((op >> 6) & 3) == 1 ? 2 : 4);
                    uint8_t mode = (op >> 3) & 7, reg = op & 7;
                    uint32_t v = read_ea(cpu, mode, reg, sz, NULL);
                    if ((op & 0xFF00) == 0x4400) { v = (uint32_t)(-(int32_t)v); write_ea(cpu, mode, reg, sz, v); }
                    else if ((op & 0xFF00) == 0x4600) { v = ~v; write_ea(cpu, mode, reg, sz, v); }
                    if (sz == 1) set_nz8(cpu, (uint8_t)v);
                    else if (sz == 2) set_nz16(cpu, (uint16_t)v);
                    else set_nz32(cpu, v);
                    cost = 6;
                } else if ((op & 0xFFF8) == 0x4840) { // SWAP
                    uint8_t r = op & 7;
                    cpu->d[r] = (cpu->d[r] >> 16) | (cpu->d[r] << 16);
                    set_nz32(cpu, cpu->d[r]);
                    cost = 4;
                } else if ((op & 0xFFF8) == 0x4880) { // EXT.W
                    uint8_t r = op & 7;
                    uint16_t v = (uint16_t)(int16_t)(int8_t)(cpu->d[r] & 0xFF);
                    cpu->d[r] = (cpu->d[r] & 0xFFFF0000u) | v;
                    set_nz16(cpu, v);
                    cost = 4;
                } else if ((op & 0xFFF8) == 0x48C0) { // EXT.L
                    uint8_t r = op & 7;
                    cpu->d[r] = (uint32_t)(int32_t)(int16_t)(cpu->d[r] & 0xFFFF);
                    set_nz32(cpu, cpu->d[r]);
                    cost = 4;
                } else if ((op & 0xFFF8) == 0x4E50) { // LINK
                    uint8_t r = op & 7;
                    int16_t disp = (int16_t)fetch16(cpu);
                    push32(cpu, cpu->a[r]);
                    cpu->a[r] = cpu->a[7];
                    cpu->a[7] = (uint32_t)((int32_t)cpu->a[7] + disp);
                    cost = 16;
                } else if ((op & 0xFFF8) == 0x4E58) { // UNLK
                    uint8_t r = op & 7;
                    cpu->a[7] = cpu->a[r];
                    cpu->a[r] = pop32(cpu);
                    cost = 12;
                } else if ((op & 0xFB80) == 0x4880) { // MOVEM
                    uint16_t reg_mask = fetch16(cpu);
                    bool to_reg = (op & 0x0400) != 0;
                    int sz = (op & 0x0040) ? 4 : 2;
                    uint8_t mode = (op >> 3) & 7, reg = op & 7;
                    uint32_t addr = (mode == 3 || mode == 4) ? cpu->a[reg] : calc_ea(cpu, mode, reg, sz);
                    for (int i = 0; i < 16; ++i) {
                        if (!(reg_mask & (1u << i))) continue;
                        int idx = (mode == 4) ? (15 - i) : i;
                        uint32_t* target = (idx < 8) ? &cpu->d[idx] : &cpu->a[idx - 8];
                        if (to_reg) {
                            *target = (sz == 4) ? cpu->read32(cpu->ctx, addr)
                                                : (uint32_t)(int32_t)(int16_t)cpu->read16(cpu->ctx, addr);
                            addr += (uint32_t)sz;
                        } else {
                            if (mode == 4) addr -= (uint32_t)sz;
                            if (sz == 4) cpu->write32(cpu->ctx, addr, *target);
                            else cpu->write16(cpu->ctx, addr, (uint16_t)*target);
                            if (mode != 4) addr += (uint32_t)sz;
                        }
                    }
                    if (mode == 3 || mode == 4) cpu->a[reg] = addr;
                    cost = 16;
                }
                break;
            }
            case 0x5: { // ADDQ / SUBQ / DBcc
                if ((op & 0xF0F8) == 0x50C8) { // DBcc
                    int16_t disp = (int16_t)fetch16(cpu);
                    uint8_t cond = (op >> 8) & 0xF;
                    uint8_t reg = op & 7;
                    if (!eval_cond(cpu, cond)) {
                        uint16_t cnt = (uint16_t)((cpu->d[reg] & 0xFFFFu) - 1u);
                        cpu->d[reg] = (cpu->d[reg] & 0xFFFF0000u) | cnt;
                        if (cnt != 0xFFFFu) {
                            cpu->pc = (uint32_t)((int32_t)(cpu->pc - 2) + disp);
                        }
                    }
                    cost = 10;
                } else if ((op & 0xF0C0) == 0x50C0) { // Scc
                    uint8_t cond = (op >> 8) & 0xF;
                    write_ea(cpu, (op >> 3) & 7, op & 7, 1, eval_cond(cpu, cond) ? 0xFFu : 0x00u);
                    cost = 6;
                } else {
                    uint32_t imm = (op >> 9) & 7;
                    if (imm == 0) imm = 8;
                    int sz = ((op >> 6) & 3) == 0 ? 1 : (((op >> 6) & 3) == 1 ? 2 : 4);
                    uint8_t mode = (op >> 3) & 7, reg = op & 7;
                    bool is_sub = (op & 0x0100) != 0;
                    uint32_t val = read_ea(cpu, mode, reg, sz, NULL);
                    uint32_t res = is_sub ? (val - imm) : (val + imm);
                    write_ea(cpu, mode, reg, sz, res);
                    if (mode != 1) {
                        if (sz == 1) set_nz8(cpu, (uint8_t)res);
                        else if (sz == 2) set_nz16(cpu, (uint16_t)res);
                        else set_nz32(cpu, res);
                    }
                    cost = 4;
                }
                break;
            }
            case 0x6: { // Bcc / BRA / BSR
                uint8_t cond = (op >> 8) & 0xF;
                int32_t disp = (int8_t)(op & 0xFF);
                uint32_t base_pc = cpu->pc;
                if (disp == 0) disp = (int16_t)fetch16(cpu);
                else if (disp == -1) disp = (int32_t)fetch32(cpu);
                if (cond == 0x1) { // BSR
                    push32(cpu, cpu->pc);
                    cpu->pc = (uint32_t)((int32_t)base_pc + disp);
                    cost = 18;
                } else if (eval_cond(cpu, cond)) {
                    cpu->pc = (uint32_t)((int32_t)base_pc + disp);
                    cost = 10;
                } else {
                    cost = 8;
                }
                break;
            }
            case 0x7: { // MOVEQ
                uint8_t reg = (op >> 9) & 7;
                int32_t val = (int8_t)(op & 0xFF);
                cpu->d[reg] = (uint32_t)val;
                set_nz32(cpu, cpu->d[reg]);
                cost = 4;
                break;
            }
            case 0x8: case 0xC: { // OR / DIVU / DIVS / AND / MULU / MULS / EXG
                uint8_t reg = (op >> 9) & 7;
                uint8_t opmode = (op >> 6) & 7;
                if (group == 0xC && (op & 0x0130) == 0x0100 && (opmode == 5 || opmode == 6)) { // EXG
                    uint8_t rx = reg, ry = op & 7;
                    uint32_t* p1 = (opmode == 5 && (op & 0x0008)) ? &cpu->a[rx] : &cpu->d[rx];
                    uint32_t* p2 = (opmode == 5 && (op & 0x0008)) ? &cpu->a[ry] : ((opmode == 6) ? &cpu->a[ry] : &cpu->d[ry]);
                    uint32_t tmp = *p1; *p1 = *p2; *p2 = tmp;
                    cost = 6;
                } else if (opmode == 3 || opmode == 7) {
                    uint16_t src = (uint16_t)read_ea(cpu, (op >> 3) & 7, op & 7, 2, NULL);
                    if (group == 0xC) { // MULU / MULS
                        cpu->d[reg] = (opmode == 3)
                            ? ((cpu->d[reg] & 0xFFFFu) * (uint32_t)src)
                            : (uint32_t)((int32_t)(int16_t)(cpu->d[reg] & 0xFFFFu) * (int32_t)(int16_t)src);
                        set_nz32(cpu, cpu->d[reg]);
                        cost = 54;
                    } else if (src != 0) { // DIVU / DIVS
                        if (opmode == 3) {
                            uint32_t q = cpu->d[reg] / src, r = cpu->d[reg] % src;
                            cpu->d[reg] = (r << 16) | (q & 0xFFFFu);
                        } else {
                            int32_t q = (int32_t)cpu->d[reg] / (int16_t)src;
                            int32_t r = (int32_t)cpu->d[reg] % (int16_t)src;
                            cpu->d[reg] = (((uint32_t)r & 0xFFFFu) << 16) | ((uint32_t)q & 0xFFFFu);
                        }
                        set_nz16(cpu, (uint16_t)cpu->d[reg]);
                        cost = 120;
                    }
                } else {
                    int sz = (opmode & 3) == 0 ? 1 : ((opmode & 3) == 1 ? 2 : 4);
                    uint32_t ea_val = read_ea(cpu, (op >> 3) & 7, op & 7, sz, NULL);
                    uint32_t res = (group == 0xC) ? (cpu->d[reg] & ea_val) : (cpu->d[reg] | ea_val);
                    if ((opmode & 4) == 0) {
                        if (sz == 1) { cpu->d[reg] = (cpu->d[reg] & ~0xFFu) | (res & 0xFFu); set_nz8(cpu, (uint8_t)res); }
                        else if (sz == 2) { cpu->d[reg] = (cpu->d[reg] & ~0xFFFFu) | (res & 0xFFFFu); set_nz16(cpu, (uint16_t)res); }
                        else { cpu->d[reg] = res; set_nz32(cpu, res); }
                    } else {
                        write_ea(cpu, (op >> 3) & 7, op & 7, sz, res);
                    }
                    cost = 6;
                }
                break;
            }
            case 0xE: { // Shifts & Rotates (LSL/LSR/ASL/ASR/ROL/ROR)
                uint8_t reg = op & 7;
                uint8_t cnt = (op & 0x0020) ? (uint8_t)(cpu->d[(op >> 9) & 7] & 63) : (uint8_t)((op >> 9) & 7);
                if (!(op & 0x0020) && cnt == 0) cnt = 8;
                bool left = (op & 0x0100) != 0;
                uint8_t kind = (op >> 3) & 3;
                uint32_t v = cpu->d[reg];
                if (kind == 1) v = left ? (v << cnt) : (v >> cnt); // LSL/LSR
                else if (kind == 0) v = left ? (v << cnt) : (uint32_t)((int32_t)v >> cnt); // ASL/ASR
                else if (kind == 2) { // ROXL/ROXR
                    uint32_t x = (cpu->sr & SR_X) ? 1u : 0u;
                    for (uint8_t i = 0; i < cnt; ++i) {
                        if (left) {
                            uint32_t msb = (v >> 31) & 1u;
                            v = (v << 1) | x;
                            x = msb;
                        } else {
                            uint32_t lsb = v & 1u;
                            v = (v >> 1) | (x << 31);
                            x = lsb;
                        }
                    }
                    if (x) cpu->sr |= (SR_X | SR_C); else cpu->sr &= ~(SR_X | SR_C);
                } else if (kind == 3) {
                    uint8_t r = cnt & 31;
                    v = left ? ((v << r) | (v >> (32 - r))) : ((v >> r) | (v << (32 - r)));
                }
                cpu->d[reg] = v;
                set_nz32(cpu, v);
                cost = 8 + cnt * 2;
                break;
            }
            case 0x9: // SUB
            case 0xD: { // ADD
                bool is_sub = (group == 0x9);
                uint8_t reg = (op >> 9) & 7;
                uint8_t opmode = (op >> 6) & 7;
                int sz = (opmode & 3) == 0 ? 1 : ((opmode & 3) == 1 ? 2 : 4);
                uint32_t ea_val = read_ea(cpu, (op >> 3) & 7, op & 7, sz, NULL);
                uint32_t res = is_sub ? (cpu->d[reg] - ea_val) : (cpu->d[reg] + ea_val);
                if (opmode == 3 || opmode == 7) { // ADDA / SUBA
                    if (opmode == 3) ea_val = (uint32_t)(int32_t)(int16_t)ea_val;
                    cpu->a[reg] = is_sub ? (cpu->a[reg] - ea_val) : (cpu->a[reg] + ea_val);
                } else if ((opmode & 4) == 0) {
                    if (sz == 1) { cpu->d[reg] = (cpu->d[reg] & ~0xFFu) | (res & 0xFFu); set_nz8(cpu, (uint8_t)res); }
                    else if (sz == 2) { cpu->d[reg] = (cpu->d[reg] & ~0xFFFFu) | (res & 0xFFFFu); set_nz16(cpu, (uint16_t)res); }
                    else { cpu->d[reg] = res; set_nz32(cpu, res); }
                } else {
                    uint32_t mres = is_sub ? (ea_val - cpu->d[reg]) : (ea_val + cpu->d[reg]);
                    write_ea(cpu, (op >> 3) & 7, op & 7, sz, mres);
                    if (sz == 1) set_nz8(cpu, (uint8_t)mres);
                    else if (sz == 2) set_nz16(cpu, (uint16_t)mres);
                    else set_nz32(cpu, mres);
                }
                cost = 6;
                break;
            }
            case 0xB: { // CMP / CMPA / EOR / CMPM
                uint8_t reg = (op >> 9) & 7;
                uint8_t opmode = (op >> 6) & 7;
                if (opmode == 3 || opmode == 7) { // CMPA
                    int sz = (opmode == 3) ? 2 : 4;
                    uint32_t ea_val = read_ea(cpu, (op >> 3) & 7, op & 7, sz, NULL);
                    if (sz == 2) ea_val = (uint32_t)(int32_t)(int16_t)ea_val;
                    set_nz32(cpu, cpu->a[reg] - ea_val);
                } else if (opmode >= 4 && ((op >> 3) & 7) == 1) { // CMPM
                    int sz = (opmode == 4) ? 1 : ((opmode == 5) ? 2 : 4);
                    uint8_t ay = op & 7;
                    uint32_t src = read_ea(cpu, 3, ay, sz, NULL);
                    uint32_t dst = read_ea(cpu, 3, reg, sz, NULL);
                    if (sz == 1) set_nz8(cpu, (uint8_t)(dst - src));
                    else if (sz == 2) set_nz16(cpu, (uint16_t)(dst - src));
                    else set_nz32(cpu, dst - src);
                } else if (opmode >= 4) { // EOR
                    int sz = (opmode == 4) ? 1 : ((opmode == 5) ? 2 : 4);
                    uint32_t ea_val = read_ea(cpu, (op >> 3) & 7, op & 7, sz, NULL);
                    uint32_t res = ea_val ^ cpu->d[reg];
                    write_ea(cpu, (op >> 3) & 7, op & 7, sz, res);
                    if (sz == 1) set_nz8(cpu, (uint8_t)res);
                    else if (sz == 2) set_nz16(cpu, (uint16_t)res);
                    else set_nz32(cpu, res);
                } else {
                    int sz = (opmode == 0) ? 1 : ((opmode == 1) ? 2 : 4);
                    uint32_t ea_val = read_ea(cpu, (op >> 3) & 7, op & 7, sz, NULL);
                    if (sz == 1) set_nz8(cpu, (uint8_t)(cpu->d[reg] - ea_val));
                    else if (sz == 2) set_nz16(cpu, (uint16_t)(cpu->d[reg] - ea_val));
                    else set_nz32(cpu, cpu->d[reg] - ea_val);
                }
                cost = 6;
                break;
            }
            default:
                cost = 4;
                break;
        }
        cpu->cycles -= cost;
    }
    return cycles - cpu->cycles;
}
