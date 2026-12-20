#include "m68k.hpp"
#include <cstring>

using cave::s16;
using cave::s32;
using cave::s64;
using cave::s8;
using cave::u16;
using cave::u32;
using cave::u64;
using cave::u8;

namespace {

using S = m68k_state_t;

enum : u16 { kC = 0x01, kV = 0x02, kZ = 0x04, kN = 0x08, kX = 0x10, kS = 0x2000 };
constexpr u32 kBus = 0xFFFFFFu;

u32 rd8(S& c, u32 a) { return c.read8(c.ctx, a & kBus); }
u32 rd16(S& c, u32 a) { return c.read16(c.ctx, a & kBus); }
u32 rd32(S& c, u32 a) { return c.read32(c.ctx, a & kBus); }
void wr8(S& c, u32 a, u32 v) { c.write8(c.ctx, a & kBus, static_cast<u8>(v)); }
void wr16(S& c, u32 a, u32 v) { c.write16(c.ctx, a & kBus, static_cast<u16>(v)); }
void wr32(S& c, u32 a, u32 v) { c.write32(c.ctx, a & kBus, v); }

u32 rd(S& c, u32 a, u32 sz) { return sz == 1 ? rd8(c, a) : sz == 2 ? rd16(c, a) : rd32(c, a); }
void wr(S& c, u32 a, u32 v, u32 sz) {
    if (sz == 1) wr8(c, a, v);
    else if (sz == 2) wr16(c, a, v);
    else wr32(c, a, v);
}

u32 fetch16(S& c) { const u32 v = rd16(c, c.pc); c.pc += 2; return v; }
u32 fetch32(S& c) { const u32 v = rd32(c, c.pc); c.pc += 4; return v; }
void push16(S& c, u32 v) { c.a[7] -= 2; wr16(c, c.a[7], v); }
void push32(S& c, u32 v) { c.a[7] -= 4; wr32(c, c.a[7], v); }
u32 pop16(S& c) { const u32 v = rd16(c, c.a[7]); c.a[7] += 2; return v; }
u32 pop32(S& c) { const u32 v = rd32(c, c.a[7]); c.a[7] += 4; return v; }

constexpr u32 mask_of(u32 sz) { return sz == 1 ? 0xFFu : sz == 2 ? 0xFFFFu : 0xFFFFFFFFu; }
constexpr u32 msb_of(u32 sz) { return sz == 1 ? 0x80u : sz == 2 ? 0x8000u : 0x80000000u; }
u32 sext16(u32 v) { return static_cast<u32>(static_cast<s32>(static_cast<s16>(v))); }
u32 sext8(u32 v) { return static_cast<u32>(static_cast<s32>(static_cast<s8>(v))); }

void use(S& c, s32 n) { c.cycles -= n; }

void set_sr(S& c, u32 v) {
    v &= 0xA71Fu;
    if ((c.sr ^ v) & kS) {
        if (v & kS) { c.usp = c.a[7]; c.a[7] = c.ssp; }
        else        { c.ssp = c.a[7]; c.a[7] = c.usp; }
    }
    c.sr = static_cast<u16>(v);
}
void set_flag(S& c, u16 f, bool on) {
    c.sr = static_cast<u16>(on ? (c.sr | f) : (c.sr & ~f));
}
void set_ccr(S& c, u32 bits, u32 affected) {
    c.sr = static_cast<u16>((c.sr & ~affected) | (bits & affected));
}

void exception(S& c, u32 vec, u32 ret_pc, s32 cost) {
    const u16 old = c.sr;
    set_sr(c, (old | kS) & ~0x8000u);
    push32(c, ret_pc);
    push16(c, old);
    c.pc = rd32(c, vec * 4u);
    use(c, cost);
}

// ---- Effective operand: resolved once, so read-modify-write ops do not repeat the side effects of (An)+/-(An) ----
struct Ea {
    enum Kind : u8 { D, A, Mem, Imm } kind;
    u32 v; // register, address or immediate
};

u32 index_ea(S& c, u32 base) {
    const u32 ext = fetch16(c);
    const u32 r = (ext >> 12) & 7;
    u32 idx = (ext & 0x8000) ? c.a[r] : c.d[r];
    if (!(ext & 0x0800)) idx = sext16(idx);
    return base + idx + sext8(ext & 0xFF);
}

Ea resolve(S& c, u32 mode, u32 reg, u32 sz) {
    const s32 l = (sz == 4) ? 4 : 0;
    const u32 step = (sz == 1 && reg == 7) ? 2u : sz;
    switch (mode) {
        case 0: return {Ea::D, reg};
        case 1: return {Ea::A, reg};
        case 2: use(c, 4 + l); return {Ea::Mem, c.a[reg]};
        case 3: { use(c, 4 + l); const u32 a = c.a[reg]; c.a[reg] += step; return {Ea::Mem, a}; }
        case 4: use(c, 6 + l); c.a[reg] -= step; return {Ea::Mem, c.a[reg]};
        case 5: { use(c, 8 + l); const u32 b = c.a[reg]; return {Ea::Mem, b + sext16(fetch16(c))}; }
        case 6: use(c, 10 + l); return {Ea::Mem, index_ea(c, c.a[reg])};
        default: break;
    }
    switch (reg) {
        case 0: use(c, 8 + l); return {Ea::Mem, sext16(fetch16(c))};
        case 1: use(c, 12 + l); return {Ea::Mem, fetch32(c)};
        case 2: { use(c, 8 + l); const u32 b = c.pc; return {Ea::Mem, b + sext16(fetch16(c))}; }
        case 3: use(c, 10 + l); return {Ea::Mem, index_ea(c, c.pc)};
        default:
            use(c, 4 + l);
            if (sz == 4) return {Ea::Imm, fetch32(c)};
            return {Ea::Imm, fetch16(c) & mask_of(sz)};
    }
}

u32 ea_read(S& c, const Ea& e, u32 sz) {
    switch (e.kind) {
        case Ea::D: return c.d[e.v] & mask_of(sz);
        case Ea::A: return c.a[e.v] & mask_of(sz);
        case Ea::Mem: return rd(c, e.v, sz);
        default: return e.v;
    }
}
void set_d(S& c, u32 r, u32 v, u32 sz) {
    const u32 m = mask_of(sz);
    c.d[r] = (c.d[r] & ~m) | (v & m);
}
void ea_write(S& c, const Ea& e, u32 v, u32 sz) {
    if (e.kind == Ea::D) set_d(c, e.v, v, sz);
    else if (e.kind == Ea::A) c.a[e.v] = (sz == 2) ? sext16(v) : v;
    else if (e.kind == Ea::Mem) wr(c, e.v, v, sz);
}

// Control address (LEA/PEA/JMP/JSR): does not access memory
u32 control_ea(S& c, u32 mode, u32 reg) {
    const s32 keep = c.cycles;
    const u32 a = resolve(c, mode, reg, 2).v;
    c.cycles = keep;
    return a;
}

// ---- ALU ----
void flags_logic(S& c, u32 r, u32 sz) {
    r &= mask_of(sz);
    u32 f = 0;
    if (r == 0) f |= kZ;
    if (r & msb_of(sz)) f |= kN;
    set_ccr(c, f, kN | kZ | kV | kC);
}
// extended: keeps Z if the result is zero (ADDX/SUBX/NEGX)
u32 alu_add(S& c, u32 s, u32 d, u32 sz, bool extended = false) {
    const u32 m = mask_of(sz), h = msb_of(sz);
    const u32 x = (extended && (c.sr & kX)) ? 1u : 0u;
    const u32 r = (s + d + x) & m;
    u32 f = 0;
    if (((s & d) | (~r & (s | d))) & h) f |= kC | kX;
    if ((s ^ r) & (d ^ r) & h) f |= kV;
    if (r & h) f |= kN;
    if (r == 0) f |= extended ? (c.sr & kZ) : static_cast<u32>(kZ);
    set_ccr(c, f, kX | kN | kZ | kV | kC);
    return r;
}
u32 alu_sub(S& c, u32 s, u32 d, u32 sz, bool is_cmp = false, bool extended = false) {
    const u32 m = mask_of(sz), h = msb_of(sz);
    const u32 x = (extended && (c.sr & kX)) ? 1u : 0u;
    const u32 r = (d - s - x) & m;
    u32 f = 0;
    if (((s & ~d) | (r & ~d) | (s & r)) & h) f |= kC | kX;
    if ((s ^ d) & (r ^ d) & h) f |= kV;
    if (r & h) f |= kN;
    if (r == 0) f |= extended ? (c.sr & kZ) : static_cast<u32>(kZ);
    set_ccr(c, f, (is_cmp ? 0u : static_cast<u32>(kX)) | kN | kZ | kV | kC);
    return r;
}
u32 abcd(S& c, u32 s, u32 d) {
    u32 r = (s & 0xF) + (d & 0xF) + ((c.sr & kX) ? 1u : 0u);
    if (r > 9) r += 6;
    r += (s & 0xF0) + (d & 0xF0);
    const bool carry = r > 0x99;
    if (carry) r -= 0xA0;
    r &= 0xFF;
    set_flag(c, kC, carry); set_flag(c, kX, carry); set_flag(c, kN, (r & 0x80) != 0);
    if (r) set_flag(c, kZ, false);
    return r;
}
u32 sbcd(S& c, u32 s, u32 d) {
    s32 r = static_cast<s32>(d & 0xF) - static_cast<s32>(s & 0xF) - ((c.sr & kX) ? 1 : 0);
    if (r < 0) r -= 6;
    r += static_cast<s32>(d & 0xF0) - static_cast<s32>(s & 0xF0);
    const bool borrow = r < 0;
    if (borrow) r += 0xA0;
    const u32 v = static_cast<u32>(r) & 0xFF;
    set_flag(c, kC, borrow); set_flag(c, kX, borrow); set_flag(c, kN, (v & 0x80) != 0);
    if (v) set_flag(c, kZ, false);
    return v;
}

bool cond(const S& c, u32 cc) {
    const bool C = c.sr & kC, V = c.sr & kV, Z = c.sr & kZ, N = c.sr & kN;
    bool r = true;
    switch (cc >> 1) {
        case 0: r = true; break;             // T / F
        case 1: r = !C && !Z; break;         // HI / LS
        case 2: r = !C; break;               // CC / CS
        case 3: r = !Z; break;               // NE / EQ
        case 4: r = !V; break;               // VC / VS
        case 5: r = !N; break;               // PL / MI
        case 6: r = (N == V); break;         // GE / LT
        default: r = !Z && (N == V); break;  // GT / LE
    }
    return (cc & 1) ? !r : r;
}

// kind: 0 = AS, 1 = LS, 2 = ROX, 3 = RO
u32 shift(S& c, u32 v, u32 cnt, u32 sz, u32 kind, bool left) {
    const u32 m = mask_of(sz), h = msb_of(sz);
    v &= m;
    bool x = (c.sr & kX) != 0;
    bool carry = (kind == 2) ? x : false;
    bool ovf = false;
    for (u32 i = 0; i < cnt; ++i) {
        if (left) {
            carry = (v & h) != 0;
            u32 n = (v << 1) & m;
            if (kind == 2) n |= x ? 1u : 0u;
            else if (kind == 3) n |= carry ? 1u : 0u;
            if (kind == 0 && ((n ^ v) & h)) ovf = true;
            v = n;
        } else {
            carry = (v & 1) != 0;
            u32 n = v >> 1;
            if (kind == 0) n |= v & h;
            else if (kind == 2) n |= x ? h : 0u;
            else if (kind == 3) n |= carry ? h : 0u;
            v = n;
        }
        if (kind != 3) x = carry;
    }
    flags_logic(c, v, sz);
    set_flag(c, kC, carry);
    set_flag(c, kV, ovf);
    set_flag(c, kX, x);
    return v;
}

void illegal(S& c, u32 vec = 4) { exception(c, vec, c.pc - 2, 34); }
bool supervisor(S& c) {
    if (c.sr & kS) return true;
    illegal(c, 8);
    return false;
}

u32 size_of(u32 op) { const u32 s = (op >> 6) & 3; return s == 0 ? 1u : s == 1 ? 2u : 4u; }

// ---- Opcode groups ----
void group0(S& c, u32 op) {
    const u32 mode = (op >> 3) & 7, reg = op & 7, dn = (op >> 9) & 7;
    if ((op & 0x0138) == 0x0108) { // MOVEP
        u32 addr = c.a[reg] + sext16(fetch16(c));
        const bool is_long = op & 0x40;
        const int n = is_long ? 4 : 2;
        if (op & 0x80) {
            for (int i = n - 1; i >= 0; --i, addr += 2) wr8(c, addr, c.d[dn] >> (i * 8));
        } else {
            u32 v = 0;
            for (int i = 0; i < n; ++i, addr += 2) v = (v << 8) | rd8(c, addr);
            set_d(c, dn, v, is_long ? 4 : 2);
        }
        use(c, is_long ? 24 : 16);
        return;
    }
    if ((op & 0x0100) || (op & 0x0F00) == 0x0800) { // BTST/BCHG/BCLR/BSET
        const bool dynamic = op & 0x0100;
        const u32 bitno = dynamic ? c.d[dn] : fetch16(c);
        const u32 type = (op >> 6) & 3;
        const u32 sz = (mode == 0) ? 4 : 1;
        const u32 bit = 1u << (bitno & (sz == 4 ? 31u : 7u));
        const Ea e = resolve(c, mode, reg, sz);
        const u32 v = ea_read(c, e, sz);
        set_flag(c, kZ, (v & bit) == 0);
        if (type == 1) ea_write(c, e, v ^ bit, sz);
        else if (type == 2) ea_write(c, e, v & ~bit, sz);
        else if (type == 3) ea_write(c, e, v | bit, sz);
        use(c, (type == 0 ? (sz == 4 ? 6 : 4) : 8) + (dynamic ? 0 : 4));
        return;
    }
    const u32 sz = size_of(op);
    if (((op >> 6) & 3) == 3 || dn == 4 || dn == 7) { illegal(c); return; }
    if ((op & 0x3F) == 0x3C) { // ORI/ANDI/EORI #,CCR/SR
        if (sz == 4 || (dn != 0 && dn != 1 && dn != 5)) { illegal(c); return; }
        if (sz == 2 && !supervisor(c)) return;
        const u32 imm = fetch16(c) & (sz == 1 ? 0xFFu : 0xFFFFu);
        u32 sr = c.sr;
        if (dn == 0) sr |= imm;
        else if (dn == 1) sr &= imm | (sz == 1 ? 0xFF00u : 0u);
        else sr ^= imm;
        set_sr(c, sr);
        use(c, 20);
        return;
    }
    const u32 imm = (sz == 4) ? fetch32(c) : (fetch16(c) & mask_of(sz));
    const Ea e = resolve(c, mode, reg, sz);
    const u32 v = ea_read(c, e, sz);
    u32 r = 0;
    switch (dn) {
        case 0: r = v | imm; flags_logic(c, r, sz); break;
        case 1: r = v & imm; flags_logic(c, r, sz); break;
        case 2: r = alu_sub(c, imm, v, sz); break;
        case 3: r = alu_add(c, imm, v, sz); break;
        case 5: r = v ^ imm; flags_logic(c, r, sz); break;
        default: alu_sub(c, imm, v, sz, true); use(c, sz == 4 ? (mode ? 12 : 14) : 8); return;
    }
    ea_write(c, e, r, sz);
    use(c, mode == 0 ? (sz == 4 ? 16 : 8) : (sz == 4 ? 20 : 12));
}

void op_move(S& c, u32 op, u32 sz) {
    const Ea src = resolve(c, (op >> 3) & 7, op & 7, sz);
    const u32 v = ea_read(c, src, sz);
    const u32 dmode = (op >> 6) & 7, dreg = (op >> 9) & 7;
    if (dmode == 1) {
        c.a[dreg] = (sz == 2) ? sext16(v) : v;
        use(c, 4);
        return;
    }
    if (dmode == 7 && dreg > 1) { illegal(c); return; }
    const Ea dst = resolve(c, dmode, dreg, sz);
    if (dmode == 4) use(c, -2); // a -(An) destination costs the same as (An)
    flags_logic(c, v, sz);
    ea_write(c, dst, v, sz);
    use(c, 4);
}

void op_movem(S& c, u32 op) {
    const u32 list = fetch16(c);
    const bool to_reg = op & 0x0400;
    const u32 sz = (op & 0x40) ? 4 : 2;
    const u32 mode = (op >> 3) & 7, reg = op & 7;
    auto r = [&](u32 i) -> u32& { return i < 8 ? c.d[i] : c.a[i - 8]; };
    s32 n = 0;
    if (mode == 4) {
        u32 addr = c.a[reg];
        for (u32 i = 0; i < 16; ++i) {
            if (!(list & (1u << i))) continue;
            addr -= sz;
            wr(c, addr, r(15 - i), sz);
            ++n;
        }
        c.a[reg] = addr;
    } else {
        u32 addr = (mode == 3) ? c.a[reg] : control_ea(c, mode, reg);
        for (u32 i = 0; i < 16; ++i) {
            if (!(list & (1u << i))) continue;
            if (to_reg) { const u32 v = rd(c, addr, sz); r(i) = (sz == 2) ? sext16(v) : v; }
            else wr(c, addr, r(i), sz);
            addr += sz;
            ++n;
        }
        if (mode == 3) c.a[reg] = addr;
    }
    use(c, (to_reg ? 12 : 8) + n * (sz == 4 ? 8 : 4) + (mode >= 5 ? 4 : 0));
}

void group4(S& c, u32 op) {
    const u32 mode = (op >> 3) & 7, reg = op & 7;
    if ((op & 0x01C0) == 0x01C0) { // LEA
        c.a[(op >> 9) & 7] = control_ea(c, mode, reg);
        use(c, mode == 2 ? 4 : mode == 6 || (mode == 7 && reg == 3) || (mode == 7 && reg == 1) ? 12 : 8);
        return;
    }
    if ((op & 0x01C0) == 0x0180) { // CHK
        const s32 bound = static_cast<s16>(ea_read(c, resolve(c, mode, reg, 2), 2));
        const s32 v = static_cast<s16>(c.d[(op >> 9) & 7]);
        use(c, 10);
        if (v < 0 || v > bound) { set_flag(c, kN, v < 0); exception(c, 6, c.pc, 34); }
        return;
    }
    switch (op) {
        case 0x4AFC: illegal(c); return;
        case 0x4E70: if (supervisor(c)) use(c, 132); return; // RESET
        case 0x4E71: use(c, 4); return;
        case 0x4E72: if (supervisor(c)) { set_sr(c, fetch16(c)); c.stopped = 1; use(c, 4); } return;
        case 0x4E73: if (supervisor(c)) { const u32 s = pop16(c); c.pc = pop32(c); set_sr(c, s); use(c, 20); } return;
        case 0x4E75: c.pc = pop32(c); use(c, 16); return;
        case 0x4E76: use(c, 4); if (c.sr & kV) exception(c, 7, c.pc, 30); return;
        case 0x4E77: { const u32 f = pop16(c); set_ccr(c, f, 0x1F); c.pc = pop32(c); use(c, 20); return; }
        default: break;
    }
    if ((op & 0xFFF0) == 0x4E40) { exception(c, 32 + (op & 15), c.pc, 34); return; }
    if ((op & 0xFFF8) == 0x4E50) { // LINK
        const u32 disp = sext16(fetch16(c));
        push32(c, reg == 7 ? c.a[7] - 4 : c.a[reg]);
        c.a[reg] = c.a[7];
        c.a[7] += disp;
        use(c, 16);
        return;
    }
    if ((op & 0xFFF8) == 0x4E58) { c.a[7] = c.a[reg]; const u32 v = pop32(c); c.a[reg] = v; use(c, 12); return; }
    if ((op & 0xFFF0) == 0x4E60) { // MOVE USP
        if (!supervisor(c)) return;
        if (op & 8) c.a[reg] = c.usp; else c.usp = c.a[reg];
        use(c, 4);
        return;
    }
    if ((op & 0xFFC0) == 0x4E80) { // JSR
        const u32 t = control_ea(c, mode, reg);
        push32(c, c.pc);
        c.pc = t;
        use(c, mode == 2 ? 16 : mode == 6 ? 22 : 20);
        return;
    }
    if ((op & 0xFFC0) == 0x4EC0) { c.pc = control_ea(c, mode, reg); use(c, mode == 2 ? 8 : mode == 6 ? 14 : 12); return; }
    if ((op & 0xFFB8) == 0x4880) { // EXT
        if (op & 0x40) { c.d[reg] = sext16(c.d[reg]); flags_logic(c, c.d[reg], 4); }
        else { set_d(c, reg, sext8(c.d[reg]), 2); flags_logic(c, c.d[reg], 2); }
        use(c, 4);
        return;
    }
    if ((op & 0xFB80) == 0x4880) { op_movem(c, op); return; }
    if ((op & 0xFFF8) == 0x4840) { // SWAP
        c.d[reg] = (c.d[reg] >> 16) | (c.d[reg] << 16);
        flags_logic(c, c.d[reg], 4);
        use(c, 4);
        return;
    }
    if ((op & 0xFFC0) == 0x4840) { const u32 a = control_ea(c, mode, reg); push32(c, a); use(c, mode == 2 ? 12 : 16); return; }
    if ((op & 0xFFC0) == 0x4800) { // NBCD
        const Ea e = resolve(c, mode, reg, 1);
        ea_write(c, e, sbcd(c, ea_read(c, e, 1), 0), 1);
        use(c, mode ? 8 : 6);
        return;
    }
    if ((op & 0xFFC0) == 0x4AC0) { // TAS
        const Ea e = resolve(c, mode, reg, 1);
        const u32 v = ea_read(c, e, 1);
        flags_logic(c, v, 1);
        ea_write(c, e, v | 0x80, 1);
        use(c, mode ? 10 : 4);
        return;
    }
    if ((op & 0xC0) == 0xC0) {
        if ((op & 0x0F00) == 0x0000) { // MOVE SR,<ea> (not privileged on the 68000)
            ea_write(c, resolve(c, mode, reg, 2), c.sr, 2);
            use(c, mode ? 8 : 6);
        } else if ((op & 0x0F00) == 0x0400) { // MOVE <ea>,CCR
            set_ccr(c, ea_read(c, resolve(c, mode, reg, 2), 2), 0x1F);
            use(c, 12);
        } else if ((op & 0x0F00) == 0x0600) { // MOVE <ea>,SR
            if (!supervisor(c)) return;
            set_sr(c, ea_read(c, resolve(c, mode, reg, 2), 2));
            use(c, 12);
        } else illegal(c);
        return;
    }
    const u32 kind = (op >> 8) & 0xF;
    if (kind != 0x0 && kind != 0x2 && kind != 0x4 && kind != 0x6 && kind != 0xA) { illegal(c); return; }
    const u32 sz = size_of(op);
    const Ea e = resolve(c, mode, reg, sz);
    const u32 v = ea_read(c, e, sz);
    u32 r = 0;
    switch (kind) {
        case 0x0: r = alu_sub(c, v, 0, sz, false, true); break;      // NEGX
        case 0x2: flags_logic(c, 0, sz); break;                      // CLR
        case 0x4: r = alu_sub(c, v, 0, sz); break;                   // NEG
        case 0x6: r = ~v & mask_of(sz); flags_logic(c, r, sz); break; // NOT
        default: flags_logic(c, v, sz); use(c, 4); return;           // TST
    }
    ea_write(c, e, r, sz);
    use(c, mode ? (sz == 4 ? 12 : 8) : (sz == 4 ? 6 : 4));
}

void group5(S& c, u32 op) {
    const u32 mode = (op >> 3) & 7, reg = op & 7;
    if ((op & 0xC0) == 0xC0) {
        const bool t = cond(c, (op >> 8) & 0xF);
        if (mode == 1) { // DBcc
            const u32 base = c.pc;
            const u32 disp = sext16(fetch16(c));
            if (t) { use(c, 12); return; }
            const u32 n = (c.d[reg] - 1) & 0xFFFF;
            set_d(c, reg, n, 2);
            if (n != 0xFFFF) { c.pc = base + disp; use(c, 10); }
            else use(c, 14);
            return;
        }
        ea_write(c, resolve(c, mode, reg, 1), t ? 0xFF : 0, 1);
        use(c, mode ? 8 : (t ? 6 : 4));
        return;
    }
    const u32 imm = ((op >> 9) & 7) ? ((op >> 9) & 7) : 8;
    const bool sub = op & 0x0100;
    if (mode == 1) { c.a[reg] += sub ? (0u - imm) : imm; use(c, 8); return; }
    const u32 sz = size_of(op);
    const Ea e = resolve(c, mode, reg, sz);
    const u32 v = ea_read(c, e, sz);
    ea_write(c, e, sub ? alu_sub(c, imm, v, sz) : alu_add(c, imm, v, sz), sz);
    use(c, mode ? (sz == 4 ? 12 : 8) : (sz == 4 ? 8 : 4));
}

void group6(S& c, u32 op) {
    const u32 cc = (op >> 8) & 0xF;
    const u32 base = c.pc;
    const bool word = (op & 0xFF) == 0;
    const u32 disp = word ? sext16(fetch16(c)) : sext8(op & 0xFF);
    if (cc == 1) { push32(c, c.pc); c.pc = base + disp; use(c, 18); }
    else if (cond(c, cc)) { c.pc = base + disp; use(c, 10); }
    else use(c, word ? 12 : 8);
}

void op_div(S& c, u32 op, bool is_signed) {
    const u32 dn = (op >> 9) & 7;
    const u32 s = ea_read(c, resolve(c, (op >> 3) & 7, op & 7, 2), 2);
    if (s == 0) { exception(c, 5, c.pc, 38); return; }
    set_flag(c, kC, false);
    u32 q = 0, r = 0;
    bool ovf = false;
    if (is_signed) {
        const s64 n = static_cast<s32>(c.d[dn]), dv = static_cast<s16>(s);
        const s64 sq = n / dv;
        ovf = sq > 32767 || sq < -32768;
        q = static_cast<u32>(sq);
        r = static_cast<u32>(n % dv);
    } else {
        q = c.d[dn] / s;
        r = c.d[dn] % s;
        ovf = q > 0xFFFF;
    }
    use(c, is_signed ? 150 : 130);
    if (ovf) { set_flag(c, kV, true); return; }
    c.d[dn] = (r << 16) | (q & 0xFFFF);
    flags_logic(c, q, 2);
}

// OR / AND (groups 8 and C), with DIV/MUL, BCD and EXG
void group8C(S& c, u32 op) {
    const bool is_and = (op >> 12) == 0xC;
    const u32 dn = (op >> 9) & 7, opmode = (op >> 6) & 7, mode = (op >> 3) & 7, reg = op & 7;
    if ((opmode & 3) == 3) {
        const bool sgn = opmode == 7;
        if (!is_and) { op_div(c, op, sgn); return; }
        const u32 s = ea_read(c, resolve(c, mode, reg, 2), 2);
        c.d[dn] = sgn ? static_cast<u32>(static_cast<s32>(static_cast<s16>(s)) * static_cast<s16>(c.d[dn]))
                      : s * (c.d[dn] & 0xFFFF);
        flags_logic(c, c.d[dn], 4);
        use(c, 54);
        return;
    }
    if (opmode >= 4 && mode <= 1) {
        if (opmode == 4) { // ABCD / SBCD
            if (mode == 0) {
                const u32 s = c.d[reg] & 0xFF, d = c.d[dn] & 0xFF;
                set_d(c, dn, is_and ? abcd(c, s, d) : sbcd(c, s, d), 1);
                use(c, 6);
            } else {
                const u32 s = ea_read(c, resolve(c, 4, reg, 1), 1);
                const Ea e = resolve(c, 4, dn, 1);
                const u32 d = ea_read(c, e, 1);
                ea_write(c, e, is_and ? abcd(c, s, d) : sbcd(c, s, d), 1);
                use(c, 6);
            }
            return;
        }
        if (!is_and || (opmode == 6 && mode == 0)) { illegal(c); return; }
        u32& x = (opmode == 5 && mode == 1) ? c.a[dn] : c.d[dn]; // EXG
        u32& y = (mode == 1) ? c.a[reg] : c.d[reg];
        const u32 t = x; x = y; y = t;
        use(c, 6);
        return;
    }
    const u32 sz = size_of(op);
    const Ea e = resolve(c, mode, reg, sz);
    const u32 v = ea_read(c, e, sz);
    const u32 r = is_and ? (v & c.d[dn]) : (v | c.d[dn]);
    flags_logic(c, r, sz);
    if (opmode & 4) { ea_write(c, e, r, sz); use(c, sz == 4 ? 12 : 8); }
    else { set_d(c, dn, r, sz); use(c, sz == 4 ? 6 : 4); }
}

// SUB / ADD (groups 9 and D), with SUBA/ADDA and SUBX/ADDX
void group9D(S& c, u32 op) {
    const bool is_add = (op >> 12) == 0xD;
    const u32 dn = (op >> 9) & 7, opmode = (op >> 6) & 7, mode = (op >> 3) & 7, reg = op & 7;
    if ((opmode & 3) == 3) {
        const u32 sz = (opmode == 3) ? 2 : 4;
        u32 v = ea_read(c, resolve(c, mode, reg, sz), sz);
        if (sz == 2) v = sext16(v);
        c.a[dn] = is_add ? c.a[dn] + v : c.a[dn] - v;
        use(c, sz == 2 ? 8 : 6);
        return;
    }
    const u32 sz = size_of(op);
    auto alu = [&](u32 s, u32 d, bool ext) {
        return is_add ? alu_add(c, s, d, sz, ext) : alu_sub(c, s, d, sz, false, ext);
    };
    if ((opmode & 4) && mode <= 1) { // ADDX / SUBX
        if (mode == 0) {
            set_d(c, dn, alu(c.d[reg] & mask_of(sz), c.d[dn] & mask_of(sz), true), sz);
            use(c, sz == 4 ? 8 : 4);
        } else {
            const u32 s = ea_read(c, resolve(c, 4, reg, sz), sz);
            const Ea e = resolve(c, 4, dn, sz);
            const u32 d = ea_read(c, e, sz);
            ea_write(c, e, alu(s, d, true), sz);
            use(c, 6);
        }
        return;
    }
    const Ea e = resolve(c, mode, reg, sz);
    const u32 v = ea_read(c, e, sz);
    if (opmode & 4) { ea_write(c, e, alu(c.d[dn] & mask_of(sz), v, false), sz); use(c, sz == 4 ? 12 : 8); }
    else { set_d(c, dn, alu(v, c.d[dn] & mask_of(sz), false), sz); use(c, sz == 4 ? 6 : 4); }
}

void groupB(S& c, u32 op) {
    const u32 rn = (op >> 9) & 7, opmode = (op >> 6) & 7, mode = (op >> 3) & 7, reg = op & 7;
    if ((opmode & 3) == 3) { // CMPA
        const u32 sz = (opmode == 3) ? 2 : 4;
        u32 v = ea_read(c, resolve(c, mode, reg, sz), sz);
        if (sz == 2) v = sext16(v);
        alu_sub(c, v, c.a[rn], 4, true);
        use(c, 6);
        return;
    }
    const u32 sz = size_of(op);
    if ((opmode & 4) && mode == 1) { // CMPM
        const u32 s = ea_read(c, resolve(c, 3, reg, sz), sz);
        const u32 d = ea_read(c, resolve(c, 3, rn, sz), sz);
        alu_sub(c, s, d, sz, true);
        use(c, 4);
        return;
    }
    const Ea e = resolve(c, mode, reg, sz);
    const u32 v = ea_read(c, e, sz);
    if (opmode & 4) { // EOR
        const u32 r = (v ^ c.d[rn]) & mask_of(sz);
        flags_logic(c, r, sz);
        ea_write(c, e, r, sz);
        use(c, mode ? (sz == 4 ? 12 : 8) : (sz == 4 ? 8 : 4));
    } else {
        alu_sub(c, v, c.d[rn] & mask_of(sz), sz, true);
        use(c, sz == 4 ? 6 : 4);
    }
}

void groupE(S& c, u32 op) {
    const bool left = op & 0x0100;
    if ((op & 0xC0) == 0xC0) { // in memory, 1 bit, word
        if (op & 0x0800) { illegal(c); return; }
        const Ea e = resolve(c, (op >> 3) & 7, op & 7, 2);
        ea_write(c, e, shift(c, ea_read(c, e, 2), 1, 2, (op >> 9) & 3, left), 2);
        use(c, 8);
        return;
    }
    const u32 sz = size_of(op), reg = op & 7, f = (op >> 9) & 7;
    const u32 cnt = (op & 0x20) ? (c.d[f] & 63) : (f ? f : 8);
    set_d(c, reg, shift(c, c.d[reg], cnt, sz, (op >> 3) & 3, left), sz);
    use(c, (sz == 4 ? 8 : 6) + static_cast<s32>(cnt) * 2);
}

void step(S& c) {
    const u32 op = fetch16(c);
    switch (op >> 12) {
        case 0x0: group0(c, op); break;
        case 0x1: op_move(c, op, 1); break;
        case 0x2: op_move(c, op, 4); break;
        case 0x3: op_move(c, op, 2); break;
        case 0x4: group4(c, op); break;
        case 0x5: group5(c, op); break;
        case 0x6: group6(c, op); break;
        case 0x7: { const u32 n = (op >> 9) & 7; c.d[n] = sext8(op & 0xFF); flags_logic(c, c.d[n], 4); use(c, 4); break; }
        case 0x8: case 0xC: group8C(c, op); break;
        case 0x9: case 0xD: group9D(c, op); break;
        case 0xA: illegal(c, 10); break;
        case 0xB: groupB(c, op); break;
        case 0xE: groupE(c, op); break;
        default: illegal(c, 11); break;
    }
}

} // namespace

void m68k_init(m68k_state_t* cpu) {
    std::memset(static_cast<void*>(cpu), 0, sizeof(*cpu));
    cpu->sr = 0x2700;
}

void m68k_pulse_reset(m68k_state_t* cpu) {
    cpu->sr = 0x2700;
    cpu->stopped = 0;
    cpu->pending_irq = 0;
    cpu->irq_line = 0;
    if (cpu->read32) {
        cpu->a[7] = cpu->read32(cpu->ctx, 0);
        cpu->pc = cpu->read32(cpu->ctx, 4);
    }
}

void m68k_set_irq(m68k_state_t* cpu, u8 level) { cpu->pending_irq = level & 7; }
void m68k_set_irq_line(m68k_state_t* cpu, u8 level) { cpu->irq_line = level & 7; }

s32 m68k_execute(m68k_state_t* cpu, s32 cycles) {
    S& c = *cpu;
    c.slice = c.cycles = cycles;
    while (c.cycles > 0) {
        const u8 lvl = c.pending_irq > c.irq_line ? c.pending_irq : c.irq_line;
        if (lvl > ((c.sr >> 8) & 7) || c.pending_irq == 7) {
            c.pending_irq = 0;
            c.stopped = 0;
            exception(c, 24u + lvl, c.pc, 44);
            c.sr = static_cast<u16>((c.sr & ~0x0700) | (lvl << 8));
            continue;
        }
        if (c.stopped) { c.cycles = 0; break; }
        step(c);
    }
    const s32 used = c.slice - c.cycles;
    c.slice = c.cycles = 0;
    return used;
}
