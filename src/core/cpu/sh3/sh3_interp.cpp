#include "sh3_state.hpp"
#include "sh3_cache.hpp"
#include <algorithm>
#include <cstring>

namespace cave {

namespace {

inline u32 read_u8(Sh3State& c, u32 vaddr, u32& pen) {
    const bool unc = Sh3Cache::is_uncached_region(vaddr);
    return c.bus.read8(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), unc, pen);
}

inline u32 read_u16(Sh3State& c, u32 vaddr, u32& pen) {
    const bool unc = Sh3Cache::is_uncached_region(vaddr);
    return c.bus.read16(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), unc, pen);
}

inline u32 read_u32(Sh3State& c, u32 vaddr, u32& pen) {
    const bool unc = Sh3Cache::is_uncached_region(vaddr);
    return c.bus.read32(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), unc, pen);
}

inline void write_u8(Sh3State& c, u32 vaddr, u8 val, u32& pen) {
    const bool unc = Sh3Cache::is_uncached_region(vaddr);
    c.bus.write8(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), val, unc, pen);
}

inline void write_u16(Sh3State& c, u32 vaddr, u16 val, u32& pen) {
    const bool unc = Sh3Cache::is_uncached_region(vaddr);
    c.bus.write16(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), val, unc, pen);
}

inline void write_u32(Sh3State& c, u32 vaddr, u32 val, u32& pen) {
    if (vaddr >= 0xF0000000u && vaddr <= 0xF0FFFFFFu) {
        if (c.bus.cache_flush) c.bus.cache_flush(c.bus.ctx, vaddr, val);
        pen = 2;
        return;
    }
    const bool unc = Sh3Cache::is_uncached_region(vaddr);
    c.bus.write32(c.bus.ctx, Sh3Cache::virt_to_phys(vaddr), val, unc, pen);
}

inline void set_t(Sh3State& c, bool cond) {
    if (cond) c.sr |= Sh3State::kSrT;
    else c.sr &= ~Sh3State::kSrT;
}

inline s32 sign_ext8(u32 v) { return static_cast<s32>(static_cast<s8>(v & 0xFFu)); }
inline s32 sign_ext12(u32 v) {
    v &= 0xFFFu;
    return (v & 0x800u) ? static_cast<s32>(v | 0xFFFFF000u) : static_cast<s32>(v);
}

u32 exec_one(Sh3State& c, u16 op);

void exec_delay_slot(Sh3State& c, u32 slot_pc) {
    u32 pen = 0;
    const u16 slot_op = static_cast<u16>(read_u16(c, slot_pc, pen));
    if (c.bus.ifetch_penalty) pen += c.bus.ifetch_penalty(c.bus.ctx, slot_pc, c.total_cycles);
    c.in_delay_slot = true;
    const u32 slot_cycles = exec_one(c, slot_op);
    c.in_delay_slot = false;
    c.cycles_remaining -= (slot_cycles + pen);
    c.total_cycles += (slot_cycles + pen);
}

u32 exec_one(Sh3State& c, u16 op) {
    const u32 n = (op >> 8) & 0xF;
    const u32 m = (op >> 4) & 0xF;
    const u32 d4 = op & 0xF;
    const u32 d8 = op & 0xFF;
    u32 cycles = 1;
    u32 pen = 0;

    switch (op >> 12) {
        case 0x0:
            if (op == 0x0009) { // NOP
            } else if (op == 0x000B) { // RTS
                const u32 target = c.pr;
                exec_delay_slot(c, c.pc + 2);
                c.pc = target;
                return 2;
            } else if (op == 0x002B) { // RTE
                const u32 target = c.spc;
                const u32 new_sr = c.ssr;
                exec_delay_slot(c, c.pc + 2);
                sh3_set_sr(c, new_sr);
                c.pc = target;
                return 4;
            } else if ((op & 0xF0FF) == 0x0029) { // MOVT Rn
                c.r[n] = c.sr & Sh3State::kSrT;
            } else if ((op & 0xF00F) == 0x0004) { // MOV.B Rm, @(R0, Rn)
                write_u8(c, c.r[0] + c.r[n], static_cast<u8>(c.r[m]), pen);
                cycles += pen;
            } else if ((op & 0xF00F) == 0x0005) { // MOV.W Rm, @(R0, Rn)
                write_u16(c, c.r[0] + c.r[n], static_cast<u16>(c.r[m]), pen);
                cycles += pen;
            } else if ((op & 0xF00F) == 0x0006) { // MOV.L Rm, @(R0, Rn)
                write_u32(c, c.r[0] + c.r[n], c.r[m], pen);
                cycles += pen;
            } else if ((op & 0xF00F) == 0x000C) { // MOV.B @(R0, Rm), Rn
                c.r[n] = static_cast<u32>(sign_ext8(read_u8(c, c.r[0] + c.r[m], pen)));
                cycles += pen;
            } else if ((op & 0xF00F) == 0x000D) { // MOV.W @(R0, Rm), Rn
                c.r[n] = static_cast<u32>(static_cast<s16>(read_u16(c, c.r[0] + c.r[m], pen)));
                cycles += pen;
            } else if ((op & 0xF00F) == 0x000E) { // MOV.L @(R0, Rm), Rn
                c.r[n] = read_u32(c, c.r[0] + c.r[m], pen);
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x002A) { // STS PR, Rn
                c.r[n] = c.pr;
            } else if ((op & 0xF0FF) == 0x000A) { // STS MACH, Rn
                c.r[n] = c.mach;
            } else if ((op & 0xF0FF) == 0x001A) { // STS MACL, Rn
                c.r[n] = c.macl;
            } else if ((op & 0xF0FF) == 0x0002) { // STC SR, Rn
                c.r[n] = c.sr;
            } else if ((op & 0xF0FF) == 0x0012) { // STC GBR, Rn
                c.r[n] = c.gbr;
            } else if ((op & 0xF0FF) == 0x0022) { // STC VBR, Rn
                c.r[n] = c.vbr;
            } else if ((op & 0xF0FF) == 0x0032) { // STC SSR, Rn
                c.r[n] = c.ssr;
            } else if ((op & 0xF0FF) == 0x0042) { // STC SPC, Rn
                c.r[n] = c.spc;
            } else if ((op & 0xF00F) == 0x0007) { // MUL.L Rm, Rn
                c.macl = c.r[n] * c.r[m];
                cycles = 3;
            } else if ((op & 0xF0FF) == 0x0023) { // BRAF Rn
                const u32 target = c.pc + 4 + c.r[n];
                exec_delay_slot(c, c.pc + 2);
                c.pc = target;
                return 2;
            } else if ((op & 0xF0FF) == 0x0003) { // BSRF Rn
                const u32 target = c.pc + 4 + c.r[n];
                c.pr = c.pc + 4;
                exec_delay_slot(c, c.pc + 2);
                c.pc = target;
                return 2;
            } else if (op == 0x001B) { // SLEEP
                c.sleeping = true;
                cycles = 3;
            } else if (op == 0x0019) { // DIV0U
                c.sr &= ~(Sh3State::kSrM | Sh3State::kSrQ | Sh3State::kSrT);
            } else if (op == 0x0008) { // CLRT
                c.sr &= ~Sh3State::kSrT;
            } else if (op == 0x0018) { // SETT
                c.sr |= Sh3State::kSrT;
            } else if (op == 0x0028) { // CLRMAC
                c.mach = 0;
                c.macl = 0;
            } else if ((op & 0xF00F) == 0x000F) { // MAC.L @Rm+, @Rn+
                const s64 a = static_cast<s32>(read_u32(c, c.r[n], pen));
                c.r[n] += 4;
                u32 pen2 = 0;
                const s64 b = static_cast<s32>(read_u32(c, c.r[m], pen2));
                c.r[m] += 4;
                s64 mac = (static_cast<s64>(static_cast<s32>(c.mach)) << 32) | c.macl;
                mac += a * b;
                if (c.sr & Sh3State::kSrS) {
                    if (mac > 0x00007FFFFFFFFFFFLL) mac = 0x00007FFFFFFFFFFFLL;
                    else if (mac < -0x0000800000000000LL) mac = -0x0000800000000000LL;
                }
                c.mach = static_cast<u32>(static_cast<u64>(mac) >> 32);
                c.macl = static_cast<u32>(static_cast<u64>(mac) & 0xFFFFFFFFu);
                cycles = 3 + pen + pen2;
            }
            break;

        case 0x1: // MOV.L Rm, @(disp, Rn)
            write_u32(c, c.r[n] + (d4 * 4u), c.r[m], pen);
            cycles += pen;
            break;

        case 0x2:
            switch (op & 0xF) {
                case 0x0: write_u8(c, c.r[n], static_cast<u8>(c.r[m]), pen); cycles += pen; break;
                case 0x1: write_u16(c, c.r[n], static_cast<u16>(c.r[m]), pen); cycles += pen; break;
                case 0x2: write_u32(c, c.r[n], c.r[m], pen); cycles += pen; break;
                case 0x4: c.r[n] -= 1; write_u8(c, c.r[n], static_cast<u8>(c.r[m]), pen); cycles += pen; break;
                case 0x5: c.r[n] -= 2; write_u16(c, c.r[n], static_cast<u16>(c.r[m]), pen); cycles += pen; break;
                case 0x6: c.r[n] -= 4; write_u32(c, c.r[n], c.r[m], pen); cycles += pen; break;
                case 0x7: { // DIV0S Rm, Rn
                    const bool q = (c.r[n] & 0x80000000u) != 0;
                    const bool m_bit = (c.r[m] & 0x80000000u) != 0;
                    if (q) c.sr |= Sh3State::kSrQ; else c.sr &= ~Sh3State::kSrQ;
                    if (m_bit) c.sr |= Sh3State::kSrM; else c.sr &= ~Sh3State::kSrM;
                    set_t(c, q != m_bit);
                    break;
                }
                case 0x8: set_t(c, (c.r[n] & c.r[m]) == 0); break; // TST
                case 0x9: c.r[n] &= c.r[m]; break; // AND
                case 0xA: c.r[n] ^= c.r[m]; break; // XOR
                case 0xB: c.r[n] |= c.r[m]; break; // OR
                case 0xD: // XTRCT Rm, Rn
                    c.r[n] = ((c.r[m] & 0xFFFFu) << 16) | (c.r[n] >> 16);
                    break;
            }
            break;

        case 0x3:
            switch (op & 0xF) {
                case 0x0: set_t(c, c.r[n] == c.r[m]); break; // CMP/EQ
                case 0x2: set_t(c, c.r[n] >= c.r[m]); break; // CMP/HS
                case 0x3: set_t(c, static_cast<s32>(c.r[n]) >= static_cast<s32>(c.r[m])); break; // CMP/GE
                case 0x4: { // DIV1 Rm, Rn
                    const u32 old_q = (c.sr & Sh3State::kSrQ) ? 1u : 0u;
                    const u32 m_bit = (c.sr & Sh3State::kSrM) ? 1u : 0u;
                    u32 new_q = (c.r[n] & 0x80000000u) ? 1u : 0u;
                    c.r[n] = (c.r[n] << 1) | (c.sr & Sh3State::kSrT);
                    const u32 tmp0 = c.r[n];
                    u32 tmp2 = 0;
                    if (old_q == 0u) {
                        if (m_bit == 0u) {
                            c.r[n] -= c.r[m];
                            tmp2 = (c.r[n] > tmp0) ? 1u : 0u;
                            new_q = (new_q == 0u) ? tmp2 : (tmp2 ^ 1u);
                        } else {
                            c.r[n] += c.r[m];
                            tmp2 = (c.r[n] < tmp0) ? 1u : 0u;
                            new_q = (new_q == 0u) ? (tmp2 ^ 1u) : tmp2;
                        }
                    } else {
                        if (m_bit == 0u) {
                            c.r[n] += c.r[m];
                            tmp2 = (c.r[n] < tmp0) ? 1u : 0u;
                            new_q = (new_q == 0u) ? tmp2 : (tmp2 ^ 1u);
                        } else {
                            c.r[n] -= c.r[m];
                            tmp2 = (c.r[n] > tmp0) ? 1u : 0u;
                            new_q = (new_q == 0u) ? (tmp2 ^ 1u) : tmp2;
                        }
                    }
                    if (new_q) c.sr |= Sh3State::kSrQ; else c.sr &= ~Sh3State::kSrQ;
                    set_t(c, new_q == m_bit);
                    break;
                }
                case 0x6: set_t(c, c.r[n] > c.r[m]); break; // CMP/HI
                case 0x7: set_t(c, static_cast<s32>(c.r[n]) > static_cast<s32>(c.r[m])); break; // CMP/GT
                case 0x8: c.r[n] -= c.r[m]; break; // SUB
                case 0xA: { // SUBC
                    const u32 t0 = c.r[n] - c.r[m];
                    const u32 t1 = t0 - (c.sr & Sh3State::kSrT);
                    set_t(c, (c.r[n] < t0) || (t0 < t1));
                    c.r[n] = t1;
                    break;
                }
                case 0xB: { // SUBV
                    const s32 a = static_cast<s32>(c.r[n]);
                    const s32 b = static_cast<s32>(c.r[m]);
                    const u32 res = c.r[n] - c.r[m];
                    const s32 sres = static_cast<s32>(res);
                    set_t(c, (a >= 0 && b < 0 && sres < 0) || (a < 0 && b >= 0 && sres >= 0));
                    c.r[n] = res;
                    break;
                }
                case 0xC: c.r[n] += c.r[m]; break; // ADD
                case 0xD: { // DMULS.L
                    const s64 res = static_cast<s64>(static_cast<s32>(c.r[n])) * static_cast<s64>(static_cast<s32>(c.r[m]));
                    c.mach = static_cast<u32>(res >> 32);
                    c.macl = static_cast<u32>(res & 0xFFFFFFFFu);
                    cycles = 3;
                    break;
                }
                case 0xE: { // ADDC
                    const u32 t0 = c.r[n] + c.r[m];
                    const u32 t1 = t0 + (c.sr & Sh3State::kSrT);
                    set_t(c, (t0 < c.r[n]) || (t1 < t0));
                    c.r[n] = t1;
                    break;
                }
                case 0xF: { // ADDV
                    const s32 a = static_cast<s32>(c.r[n]);
                    const s32 b = static_cast<s32>(c.r[m]);
                    const u32 res = c.r[n] + c.r[m];
                    const s32 sres = static_cast<s32>(res);
                    set_t(c, (a >= 0 && b >= 0 && sres < 0) || (a < 0 && b < 0 && sres >= 0));
                    c.r[n] = res;
                    break;
                }
                case 0x5: { // DMULU.L
                    const u64 res = static_cast<u64>(c.r[n]) * static_cast<u64>(c.r[m]);
                    c.mach = static_cast<u32>(res >> 32);
                    c.macl = static_cast<u32>(res & 0xFFFFFFFFu);
                    cycles = 3;
                    break;
                }
            }
            break;

        case 0x4:
            if ((op & 0xF0FF) == 0x400B) { // JSR @Rn
                const u32 target = c.r[n];
                c.pr = c.pc + 4;
                exec_delay_slot(c, c.pc + 2);
                c.pc = target;
                return 2;
            } else if ((op & 0xF0FF) == 0x402B) { // JMP @Rn
                const u32 target = c.r[n];
                exec_delay_slot(c, c.pc + 2);
                c.pc = target;
                return 2;
            } else if ((op & 0xF0FF) == 0x4022) { // STS.L PR, @-Rn
                c.r[n] -= 4;
                write_u32(c, c.r[n], c.pr, pen);
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4002) { // STS.L MACH, @-Rn
                c.r[n] -= 4;
                write_u32(c, c.r[n], c.mach, pen);
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4012) { // STS.L MACL, @-Rn
                c.r[n] -= 4;
                write_u32(c, c.r[n], c.macl, pen);
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4026) { // LDS.L @Rn+, PR
                c.pr = read_u32(c, c.r[n], pen);
                c.r[n] += 4;
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4006) { // LDS.L @Rn+, MACH
                c.mach = read_u32(c, c.r[n], pen);
                c.r[n] += 4;
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4016) { // LDS.L @Rn+, MACL
                c.macl = read_u32(c, c.r[n], pen);
                c.r[n] += 4;
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4003) { // STC.L SR, @-Rn
                c.r[n] -= 4;
                write_u32(c, c.r[n], c.sr, pen);
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4013) { // STC.L GBR, @-Rn
                c.r[n] -= 4;
                write_u32(c, c.r[n], c.gbr, pen);
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4023) { // STC.L VBR, @-Rn
                c.r[n] -= 4;
                write_u32(c, c.r[n], c.vbr, pen);
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4033) { // STC.L SSR, @-Rn
                c.r[n] -= 4;
                write_u32(c, c.r[n], c.ssr, pen);
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4043) { // STC.L SPC, @-Rn
                c.r[n] -= 4;
                write_u32(c, c.r[n], c.spc, pen);
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4007) { // LDC.L @Rn+, SR
                sh3_set_sr(c, read_u32(c, c.r[n], pen));
                c.r[n] += 4;
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4017) { // LDC.L @Rn+, GBR
                c.gbr = read_u32(c, c.r[n], pen);
                c.r[n] += 4;
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4027) { // LDC.L @Rn+, VBR
                c.vbr = read_u32(c, c.r[n], pen);
                c.r[n] += 4;
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4037) { // LDC.L @Rn+, SSR
                c.ssr = read_u32(c, c.r[n], pen);
                c.r[n] += 4;
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4047) { // LDC.L @Rn+, SPC
                c.spc = read_u32(c, c.r[n], pen);
                c.r[n] += 4;
                cycles += pen;
            } else if ((op & 0xF0FF) == 0x4000) { // SHLL
                set_t(c, (c.r[n] & 0x80000000u) != 0);
                c.r[n] <<= 1;
            } else if ((op & 0xF0FF) == 0x4001) { // SHLR
                set_t(c, (c.r[n] & 1u) != 0);
                c.r[n] >>= 1;
            } else if ((op & 0xF0FF) == 0x4020) { // SHAL
                set_t(c, (c.r[n] & 0x80000000u) != 0);
                c.r[n] <<= 1;
            } else if ((op & 0xF0FF) == 0x4021) { // SHAR
                set_t(c, (c.r[n] & 1u) != 0);
                c.r[n] = static_cast<u32>(static_cast<s32>(c.r[n]) >> 1);
            } else if ((op & 0xF0FF) == 0x4004) { // ROTL
                set_t(c, (c.r[n] & 0x80000000u) != 0);
                c.r[n] = (c.r[n] << 1) | (c.r[n] >> 31);
            } else if ((op & 0xF0FF) == 0x4005) { // ROTR
                set_t(c, (c.r[n] & 1u) != 0);
                c.r[n] = (c.r[n] >> 1) | (c.r[n] << 31);
            } else if ((op & 0xF0FF) == 0x4024) { // ROTCL
                const u32 old_t = c.sr & Sh3State::kSrT;
                set_t(c, (c.r[n] & 0x80000000u) != 0);
                c.r[n] = (c.r[n] << 1) | old_t;
            } else if ((op & 0xF0FF) == 0x4025) { // ROTCR
                const u32 old_t = (c.sr & Sh3State::kSrT) ? 0x80000000u : 0u;
                set_t(c, (c.r[n] & 1u) != 0);
                c.r[n] = (c.r[n] >> 1) | old_t;
            } else if ((op & 0xF0FF) == 0x401B) { // TAS.B @Rn
                const u8 v = static_cast<u8>(read_u8(c, c.r[n], pen));
                set_t(c, v == 0);
                u32 pen2 = 0;
                write_u8(c, c.r[n], static_cast<u8>(v | 0x80u), pen2);
                cycles = 4 + pen + pen2;
            } else if ((op & 0xF00F) == 0x400F) { // MAC.W @Rm+, @Rn+
                const s32 a = static_cast<s16>(read_u16(c, c.r[n], pen));
                c.r[n] += 2;
                u32 pen2 = 0;
                const s32 b = static_cast<s16>(read_u16(c, c.r[m], pen2));
                c.r[m] += 2;
                const s64 prod = static_cast<s64>(a) * static_cast<s64>(b);
                if (c.sr & Sh3State::kSrS) {
                    const s64 res = static_cast<s64>(static_cast<s32>(c.macl)) + prod;
                    if (res > 0x7FFFFFFFLL) { c.mach |= 1u; c.macl = 0x7FFFFFFFu; }
                    else if (res < -0x80000000LL) { c.mach |= 1u; c.macl = 0x80000000u; }
                    else { c.macl = static_cast<u32>(res); }
                } else {
                    s64 mac = (static_cast<s64>(static_cast<s32>(c.mach)) << 32) | c.macl;
                    mac += prod;
                    c.mach = static_cast<u32>(static_cast<u64>(mac) >> 32);
                    c.macl = static_cast<u32>(static_cast<u64>(mac) & 0xFFFFFFFFu);
                }
                cycles = 3 + pen + pen2;
            } else if ((op & 0xF0FF) == 0x4008) { c.r[n] <<= 2;
            } else if ((op & 0xF0FF) == 0x4009) { c.r[n] >>= 2;
            } else if ((op & 0xF0FF) == 0x4018) { c.r[n] <<= 8;
            } else if ((op & 0xF0FF) == 0x4019) { c.r[n] >>= 8;
            } else if ((op & 0xF0FF) == 0x4028) { c.r[n] <<= 16;
            } else if ((op & 0xF0FF) == 0x4029) { c.r[n] >>= 16;
            } else if ((op & 0xF0FF) == 0x4010) { // DT
                c.r[n]--;
                set_t(c, c.r[n] == 0);
            } else if ((op & 0xF00F) == 0x400C) { // SHAD Rm, Rn
                const s32 s = static_cast<s32>(c.r[m]);
                if (s >= 0) c.r[n] <<= (s & 31);
                else if ((s & 31) == 0) c.r[n] = (static_cast<s32>(c.r[n]) < 0) ? 0xFFFFFFFFu : 0u;
                else c.r[n] = static_cast<u32>(static_cast<s32>(c.r[n]) >> (32 - (s & 31)));
            } else if ((op & 0xF00F) == 0x400D) { // SHLD Rm, Rn
                const s32 s = static_cast<s32>(c.r[m]);
                if (s >= 0) c.r[n] <<= (s & 31);
                else if ((s & 31) == 0) c.r[n] = 0u;
                else c.r[n] >>= (32 - (s & 31));
            } else if ((op & 0xF0FF) == 0x400E) { sh3_set_sr(c, c.r[n]); // LDC Rn, SR
            } else if ((op & 0xF0FF) == 0x401E) { c.gbr = c.r[n];        // LDC Rn, GBR
            } else if ((op & 0xF0FF) == 0x402E) { c.vbr = c.r[n];        // LDC Rn, VBR
            } else if ((op & 0xF0FF) == 0x403E) { c.ssr = c.r[n];        // LDC Rn, SSR
            } else if ((op & 0xF0FF) == 0x404E) { c.spc = c.r[n];        // LDC Rn, SPC
            } else if ((op & 0xF0FF) == 0x400A) { c.mach = c.r[n];       // LDS Rn, MACH
            } else if ((op & 0xF0FF) == 0x401A) { c.macl = c.r[n];       // LDS Rn, MACL
            } else if ((op & 0xF0FF) == 0x402A) { c.pr = c.r[n];         // LDS Rn, PR
            }
            break;

        case 0x5: // MOV.L @(disp, Rm), Rn
            c.r[n] = read_u32(c, c.r[m] + (d4 * 4u), pen);
            cycles += pen;
            break;

        case 0x6:
            switch (op & 0xF) {
                case 0x0: c.r[n] = static_cast<u32>(sign_ext8(read_u8(c, c.r[m], pen))); cycles += pen; break;
                case 0x1: c.r[n] = static_cast<u32>(static_cast<s16>(read_u16(c, c.r[m], pen))); cycles += pen; break;
                case 0x2: c.r[n] = read_u32(c, c.r[m], pen); cycles += pen; break;
                case 0x3: c.r[n] = c.r[m]; break;
                case 0x4: c.r[n] = static_cast<u32>(sign_ext8(read_u8(c, c.r[m], pen))); c.r[m] += 1; cycles += pen; break;
                case 0x5: c.r[n] = static_cast<u32>(static_cast<s16>(read_u16(c, c.r[m], pen))); c.r[m] += 2; cycles += pen; break;
                case 0x6: c.r[n] = read_u32(c, c.r[m], pen); c.r[m] += 4; cycles += pen; break;
                case 0x7: c.r[n] = ~c.r[m]; break;
                case 0x8: c.r[n] = (c.r[m] & 0xFFFF0000u) | ((c.r[m] & 0xFFu) << 8) | ((c.r[m] >> 8) & 0xFFu); break; // SWAP.B
                case 0x9: c.r[n] = (c.r[m] >> 16) | (c.r[m] << 16); break; // SWAP.W
                case 0xA: { // NEGC Rm, Rn
                    const u32 temp = 0u - c.r[m];
                    c.r[n] = temp - (c.sr & Sh3State::kSrT);
                    set_t(c, (0u < temp) || (temp < c.r[n]));
                    break;
                }
                case 0xB: c.r[n] = static_cast<u32>(-static_cast<s32>(c.r[m])); break; // NEG
                case 0xC: c.r[n] = c.r[m] & 0xFFu; break; // EXTU.B
                case 0xD: c.r[n] = c.r[m] & 0xFFFFu; break; // EXTU.W
                case 0xE: c.r[n] = static_cast<u32>(sign_ext8(c.r[m])); break; // EXTS.B
                case 0xF: c.r[n] = static_cast<u32>(static_cast<s16>(c.r[m])); break; // EXTS.W
            }
            break;

        case 0x7: // ADD #imm, Rn
            c.r[n] += static_cast<u32>(sign_ext8(d8));
            break;

        case 0x8: {
            const u32 sub = (op >> 8) & 0xF;
            if (sub == 0x0) { write_u8(c, c.r[m] + d4, static_cast<u8>(c.r[0]), pen); cycles += pen; }
            else if (sub == 0x1) { write_u16(c, c.r[m] + d4 * 2u, static_cast<u16>(c.r[0]), pen); cycles += pen; }
            else if (sub == 0x4) { c.r[0] = static_cast<u32>(sign_ext8(read_u8(c, c.r[m] + d4, pen))); cycles += pen; }
            else if (sub == 0x5) { c.r[0] = static_cast<u32>(static_cast<s16>(read_u16(c, c.r[m] + d4 * 2u, pen))); cycles += pen; }
            else if (sub == 0x8) { set_t(c, c.r[0] == static_cast<u32>(sign_ext8(d8))); } // CMP/EQ #imm, R0
            else if (sub == 0x9) { // BT
                if (c.sr & Sh3State::kSrT) { c.pc = c.pc + 4 + static_cast<u32>(sign_ext8(d8) * 2); return 3; }
            } else if (sub == 0xB) { // BF
                if (!(c.sr & Sh3State::kSrT)) { c.pc = c.pc + 4 + static_cast<u32>(sign_ext8(d8) * 2); return 3; }
            } else if (sub == 0xD) { // BT/S
                if (c.sr & Sh3State::kSrT) {
                    const u32 target = c.pc + 4 + static_cast<u32>(sign_ext8(d8) * 2);
                    exec_delay_slot(c, c.pc + 2);
                    c.pc = target;
                    return 2;
                }
            } else if (sub == 0xF) { // BF/S
                if (!(c.sr & Sh3State::kSrT)) {
                    const u32 target = c.pc + 4 + static_cast<u32>(sign_ext8(d8) * 2);
                    exec_delay_slot(c, c.pc + 2);
                    c.pc = target;
                    return 2;
                }
            }
            break;
        }

        case 0x9: // MOV.W @(disp, PC), Rn
            c.r[n] = static_cast<u32>(static_cast<s16>(read_u16(c, c.pc + 4 + (d8 * 2u), pen)));
            cycles += pen;
            break;

        case 0xA: { // BRA label
            const u32 target = c.pc + 4 + static_cast<u32>(sign_ext12(op) * 2);
            exec_delay_slot(c, c.pc + 2);
            c.pc = target;
            return 2;
        }

        case 0xB: { // BSR label
            const u32 target = c.pc + 4 + static_cast<u32>(sign_ext12(op) * 2);
            c.pr = c.pc + 4;
            exec_delay_slot(c, c.pc + 2);
            c.pc = target;
            return 2;
        }

        case 0xC:
            if ((op & 0xFF00) == 0xC000) { write_u8(c, c.gbr + d8, static_cast<u8>(c.r[0]), pen); cycles += pen; }
            else if ((op & 0xFF00) == 0xC100) { write_u16(c, c.gbr + d8 * 2u, static_cast<u16>(c.r[0]), pen); cycles += pen; }
            else if ((op & 0xFF00) == 0xC200) { write_u32(c, c.gbr + d8 * 4u, c.r[0], pen); cycles += pen; }
            else if ((op & 0xFF00) == 0xC400) { c.r[0] = static_cast<u32>(sign_ext8(read_u8(c, c.gbr + d8, pen))); cycles += pen; }
            else if ((op & 0xFF00) == 0xC500) { c.r[0] = static_cast<u32>(static_cast<s16>(read_u16(c, c.gbr + d8 * 2u, pen))); cycles += pen; }
            else if ((op & 0xFF00) == 0xC600) { c.r[0] = read_u32(c, c.gbr + d8 * 4u, pen); cycles += pen; }
            else if ((op & 0xFF00) == 0xC300) { // TRAPA #imm
                c.ssr = c.sr;
                c.spc = c.pc + 2;
                c.tra = static_cast<u32>(d8) << 2;
                sh3_set_sr(c, c.sr | Sh3State::kSrMd | Sh3State::kSrBl | Sh3State::kSrRb);
                c.pc = c.vbr + 0x100u;
                return 8;
            }
            else if ((op & 0xFF00) == 0xC700) { // MOVA @(disp, PC), R0
                c.r[0] = (c.pc & ~3u) + 4u + (d8 * 4u);
            }
            else if ((op & 0xFF00) == 0xC800) set_t(c, (c.r[0] & d8) == 0); // TST #imm, R0
            else if ((op & 0xFF00) == 0xC900) c.r[0] &= d8;
            else if ((op & 0xFF00) == 0xCA00) c.r[0] ^= d8;
            else if ((op & 0xFF00) == 0xCB00) c.r[0] |= d8;
            break;

        case 0xD: { // MOV.L @(disp, PC), Rn
            const u32 addr = (c.pc & ~3u) + 4u + (d8 * 4u);
            c.r[n] = read_u32(c, addr, pen);
            cycles += pen;
            break;
        }

        case 0xE: // MOV #imm, Rn
            c.r[n] = static_cast<u32>(sign_ext8(d8));
            break;

        default:
            break;
    }

    c.pc += 2;
    return cycles;
}

} // namespace

void sh3_init(Sh3State& cpu) {
    std::memset(&cpu, 0, sizeof(cpu));
    cpu.sr = 0x700000F0u;
    cpu.wcr1 = 0x0AAAu;
    cpu.wcr2 = 0xFFFFu;
}

void sh3_reset(Sh3State& cpu) {
    std::memset(cpu.r, 0, sizeof(cpu.r));
    std::memset(cpu.r_bank, 0, sizeof(cpu.r_bank));
    cpu.sr = 0x700000F0u;
    cpu.pc = 0xA0000000u; // P2 uncached boot vector
    cpu.vbr = 0;
    cpu.pr = 0;
    cpu.sleeping = false;
    cpu.in_delay_slot = false;
    cpu.pending_irq = 0;
}

void sh3_set_sr(Sh3State& cpu, u32 new_sr) {
    const bool old_rb = (cpu.sr & Sh3State::kSrRb) != 0;
    const bool new_rb = (new_sr & Sh3State::kSrRb) != 0;
    if (old_rb != new_rb) {
        for (int i = 0; i < 8; ++i) {
            std::swap(cpu.r[i], cpu.r_bank[i]);
        }
    }
    cpu.sr = new_sr;
}

void sh3_raise_irq(Sh3State& cpu, u32 vec) {
    cpu.pending_irq = vec;
}

u32 sh3_step(Sh3State& cpu) {
    u32 pen = 0;
    const u16 op = static_cast<u16>(read_u16(cpu, cpu.pc, pen));
    if (cpu.bus.ifetch_penalty) {
        pen += cpu.bus.ifetch_penalty(cpu.bus.ctx, cpu.pc, cpu.total_cycles);
    }
    const u32 c = exec_one(cpu, op) + pen;
    cpu.cycles_remaining -= c;
    cpu.total_cycles += c;
    return c;
}

void sh3_execute(Sh3State& cpu, s64 cycles) {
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
        sh3_step(cpu);
    }
}

} // namespace cave
