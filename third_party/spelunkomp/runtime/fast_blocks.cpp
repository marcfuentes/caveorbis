// SPDX-License-Identifier: GPL-3.0-only
// Part of CaveOrbis (2026), not of spelunkomp: added beside its dispatcher, which calls it.
//
// The game's blocks run from a decoded copy, with the timing model off. The interpreter reads, decodes and calls a
// function for every instruction every time; here a block is decoded once, into eight bytes an instruction, and each
// instruction jumps straight to the next one's code. Nothing is made from a game's ROMs ahead of time.
//
// It does what SH3::InterpretBlock does, block by block (runtime/blocks.h): the same registers, the same cycles, and
// the cycle count exact at each access to memory (a timer or the blitter's status read in the middle of a block reads
// the same). As with the translations, a block that writes over its own code goes on with the old code to its end.
// The code is watched the same way too: a write to a page that holds decoded blocks moves the page's epoch on, and a
// block whose page has moved is compared with RAM again before it runs.
#include "blocks.h"

#include "../machine/sh3.h"
#include "../machine/sh3_ops.h"

#include <cstring>
#include <unordered_map>
#include <vector>

namespace spelunk {

namespace {

// The instructions run in place, and how `imm` is made of each one's low bits
#define FAST_OPS(X)                                                                                                    \
    X(MOV) X(ADD) X(ADDC) X(SUB) X(SUBC) X(NEG) X(NOT) X(AND) X(OR) X(XOR) X(TST) X(CMPEQ) X(CMPHS) X(CMPGE) X(CMPHI)  \
    X(CMPGT) X(CMPPZ) X(CMPPL) X(DT) X(EXTSB) X(EXTSW) X(EXTUB) X(EXTUW) X(SWAPB) X(SWAPW) X(XTRCT) X(MOVT) X(SHLL)    \
    X(SHLR) X(SHAR) X(ROTL) X(ROTR) X(ROTCL) X(ROTCR) X(SHLL2) X(SHLL8) X(SHLL16) X(SHLR2) X(SHLR8) X(SHLR16) X(SHAD)  \
    X(SHLD) X(MULL) X(MULSW) X(MULUW) X(DMULS) X(DMULU) X(STS_MACH) X(STS_MACL) X(STS_PR) X(LDS_MACH) X(LDS_MACL)      \
    X(LDS_PR) X(MOV_I) X(ADD_I) X(CMPEQ_I) X(TST_I) X(AND_I) X(OR_I) X(XOR_I) X(MOVB_L) X(MOVW_L) X(MOVL_L) X(MOVB_P)  \
    X(MOVW_P) X(MOVL_P) X(MOVB_L4) X(MOVW_L4) X(MOVL_L4) X(MOVB_L0) X(MOVW_L0) X(MOVL_L0) X(MOVB_LG) X(MOVW_LG)        \
    X(MOVL_LG) X(MOVB_S) X(MOVW_S) X(MOVL_S) X(MOVB_M) X(MOVW_M) X(MOVL_M) X(MOVB_S4) X(MOVW_S4) X(MOVL_S4) X(MOVB_S0) \
    X(MOVW_S0) X(MOVL_S0) X(MOVB_SG) X(MOVW_SG) X(MOVL_SG) X(STSL_PR) X(LDSL_PR)
// The rest: made by the decoder
//   ReadW, ReadL   a constant from the code's literal pool (mov.w / mov.l @(disp,PC)), at imm
//   Call           any other instruction, by its function: imm is the opcode
//   Count          cycles alone
//   Bt, Bf         imm where they go; the next entry's imm where the code goes on
//   Bts, Bfs       the same, with the slot next and End after it (its imm where the code goes on)
//   Bra .. Rts     the slot next, then End
//   Last           an instruction that can change what interrupts are taken, or a branch of an odd shape: its address
//                  is imm and its opcode the next entry's imm; run as the interpreter runs it
//   End, EndAt     the block's end (EndAt: at imm)
#define FAST_EXTRA(X)                                                                                                  \
    X(ReadW) X(ReadL) X(Call) X(Count) X(Bt) X(Bf) X(Bts) X(Bfs) X(Bra) X(Bsr) X(Braf) X(Bsrf) X(Jmp) X(Jsr) X(Rts)    \
    X(Last) X(End) X(EndAt)

enum class Id : uint8 {
#define X(name) name,
    FAST_OPS(X) FAST_EXTRA(X)
#undef X
};

struct FastOp {
    Id id;
    uint8 n, m;
    uint8 pre; // cycles of the instructions before it not counted yet (counted by those that touch memory, and at the end)
    uint32 imm;
};
static_assert(sizeof(FastOp) == 8);

struct FastBlock {
    uint32 pc = 1; // (never a block's: odd)
    uint32 next = 0;
    uint32 epoch = 0, epoch2 = 0;
    uint32 ops = 0, code = 0; // (where its instructions, and the code they were made from, begin)
    uint16 page = 0, page2 = 0;
    uint16 bytes = 0;
    bool wait = false; // (has a wait loop's shape: WaitAhead looks at it first)
};

const std::unordered_map<OpFn, Id> &Inline() {
    static const std::unordered_map<OpFn, Id> map = {
#define X(name) {ops::name, Id::name},
        FAST_OPS(X)
#undef X
    };
    return map;
}

} // namespace

struct SH3::FastCache {
    static constexpr uint32 kHeads = 1u << 14, kMaxBlocks = 1u << 16, kMaxOps = 1u << 20;
    std::vector<uint32> heads = std::vector<uint32>(kHeads, 0);
    std::vector<FastBlock> blocks; // (0: none)
    std::vector<FastOp> ops;
    std::vector<uint16> code; // (as it lies in RAM)
    // Each opcode's entry, but for its address (imm of the pc-relative ones) and cycles
    std::vector<Id> idOf = std::vector<Id>(0x10000, Id::Call);

    FastCache() {
        blocks.reserve(kMaxBlocks);
        ops.reserve(kMaxOps);
        code.reserve(kMaxOps);
        for (uint32 op = 0; op < 0x10000; op++) {
            const auto it = Inline().find(s_ops[op]);
            if (it != Inline().end()) {
                idOf[op] = it->second;
            }
        }
        // (functions of the same body may be one to the linker)
        for (uint32 op = 0x4020; op < 0x5000; op += 0x100) { // shal: shll's own work
            idOf[op] = Id::SHLL;
        }
        Clear();
    }
    void Clear() {
        std::fill(heads.begin(), heads.end(), 0);
        blocks.assign(1, FastBlock{});
        ops.clear();
        code.clear();
    }
    static uint32 Head(uint32 pc) {
        return ((pc >> 1) ^ (pc >> 15)) & (kHeads - 1);
    }
};

void SH3::DeleteFastCache(FastCache *cache) {
    delete cache;
}

namespace {

bool PcRelative(OpFn f) {
    return f == ops::MOVW_PC || f == ops::MOVL_PC || f == ops::MOVA;
}

// One instruction that does not end a block, at `pc`. `pending`: the cycles not counted yet before it, and after
void DecodeOne(std::vector<FastOp> &out, const std::vector<Id> &idOf, uint32 pc, uint16 op, uint32 &pending) {
    const OpFn f = SH3::s_ops[op];
    const uint32 cycles = SH3::s_cycles[op];
    FastOp o{idOf[op], static_cast<uint8>((op >> 8) & 15), static_cast<uint8>((op >> 4) & 15), 0, 0};
    const auto counted = [&] { // (an access to memory: the count is brought up to it)
        o.pre = static_cast<uint8>(pending);
        pending = 0;
    };
    if (PcRelative(f)) {
        const uint32 d = op & 0xFF;
        if (f == ops::MOVA) {
            o.id = Id::MOV_I;
            o.n = 0;
            o.imm = (pc & ~3u) + 4 + d * 4;
        } else {
            o.id = f == ops::MOVW_PC ? Id::ReadW : Id::ReadL;
            o.imm = f == ops::MOVW_PC ? pc + 4 + d * 2 : (pc & ~3u) + 4 + d * 4;
            counted();
        }
    } else if (f == ops::NOP) {
        pending += cycles;
        if (pending > 200) {
            o.id = Id::Count;
            counted();
            out.push_back(o);
        }
        return;
    } else {
        const uint32 d = op & 15, u = op & 0xFF;
        switch (o.id) {
        case Id::MOV_I: case Id::ADD_I: case Id::CMPEQ_I: o.imm = ops::SignExtend8(u); break;
        case Id::TST_I: case Id::AND_I: case Id::OR_I: case Id::XOR_I: o.imm = u; break;
        case Id::MOVB_L4: case Id::MOVB_S4: o.imm = d; counted(); break;
        case Id::MOVW_L4: case Id::MOVW_S4: o.imm = d * 2; counted(); break;
        case Id::MOVL_L4: case Id::MOVL_S4: o.imm = d * 4; counted(); break;
        case Id::MOVB_LG: case Id::MOVB_SG: o.imm = u; counted(); break;
        case Id::MOVW_LG: case Id::MOVW_SG: o.imm = u * 2; counted(); break;
        case Id::MOVL_LG: case Id::MOVL_SG: o.imm = u * 4; counted(); break;
        case Id::MOVB_L: case Id::MOVW_L: case Id::MOVL_L: case Id::MOVB_P: case Id::MOVW_P: case Id::MOVL_P:
        case Id::MOVB_L0: case Id::MOVW_L0: case Id::MOVL_L0: case Id::MOVB_S: case Id::MOVW_S: case Id::MOVL_S:
        case Id::MOVB_M: case Id::MOVW_M: case Id::MOVL_M: case Id::MOVB_S0: case Id::MOVW_S0: case Id::MOVL_S0:
        case Id::STSL_PR: case Id::LDSL_PR: counted(); break;
        case Id::Call: o.imm = op; counted(); break;
        default: break;
        }
    }
    pending += cycles;
    if (pending > 200) { // (`pre` is a byte)
        out.push_back(o);
        o = FastOp{Id::Count, 0, 0, static_cast<uint8>(pending), 0};
        pending = 0;
    }
    out.push_back(o);
}

} // namespace

// The block at `pc` (in main RAM), decoded: its index, or 0 if it runs off RAM's end
uint32 SH3::FastDecode(FastCache &cache, uint32 pc) {
    const uint32 phys = pc & (kRamSize - 1);
    if (phys + (kMaxBlockInstructions + 1) * 2 > kRamSize || (pc & 1)) {
        return 0;
    }
    if (cache.blocks.size() >= FastCache::kMaxBlocks || cache.ops.size() + 2 * kMaxBlockInstructions + 8 > FastCache::kMaxOps ||
        cache.code.size() + kMaxBlockInstructions + 1 > FastCache::kMaxOps) {
        cache.Clear();
    }
    using namespace ops;
    FastBlock b;
    b.pc = pc;
    b.ops = static_cast<uint32>(cache.ops.size());
    b.code = static_cast<uint32>(cache.code.size());
    std::vector<FastOp> &out = cache.ops;
    uint32 pending = 0, a = pc;
    unsigned halves = 0;
    for (;;) {
        const uint16 op = Fetch(a);
        halves++;
        if (EndsBlock(op) == BlockEnd::No) {
            DecodeOne(out, cache.idOf, a, op, pending);
            a += 2;
            if (halves == kMaxBlockInstructions) {
                out.push_back({Id::EndAt, 0, 0, static_cast<uint8>(pending), a});
                break;
            }
            continue;
        }
        const OpFn f = s_ops[op];
        const uint8 n = (op >> 8) & 15, pre = static_cast<uint8>(pending);
        const uint32 near = a + 4 + SignExtend8(op & 0xFF) * 2;
        if (f == BT || f == BF) {
            out.push_back({f == BT ? Id::Bt : Id::Bf, 0, 0, pre, near});
            out.push_back({Id::EndAt, 0, 0, 0, a + 2});
            break;
        }
        const uint16 slot = Fetch(a + 2);
        const bool plain = f != RTE && EndsBlock(op) == BlockEnd::Branch && EndsBlock(slot) == BlockEnd::No;
        if (!plain) {
            out.push_back({Id::Last, 0, 0, pre, a});
            out.push_back({Id::EndAt, 0, 0, 0, op});
            // (its slot, if it has one, is read as it runs)
            break;
        }
        halves++;
        FastOp o{Id::Bra, n, 0, pre, a + 4};
        if (f == BTS || f == BFS) {
            o.id = f == BTS ? Id::Bts : Id::Bfs;
            o.imm = near;
        } else if (f == BRA || f == BSR) {
            o.id = f == BRA ? Id::Bra : Id::Bsr;
            o.imm = a + 4 + SignExtend12(op & 0xFFF) * 2;
        } else {
            o.id = f == BRAF ? Id::Braf : f == BSRF ? Id::Bsrf : f == JMP ? Id::Jmp : f == JSR ? Id::Jsr : Id::Rts;
        }
        const size_t at = out.size();
        out.push_back(o);
        pending = 0;
        DecodeOne(out, cache.idOf, a + 2, slot, pending);
        if (out.size() == at + 1) { // (a nop's entry: always one, so End is found at a fixed place)
            out.push_back({Id::Count, 0, 0, 0, 0});
        }
        // (what follows: the code's next address for bt/s and bf/s, the return address for the calls)
        out.push_back({Id::End, 0, 0, static_cast<uint8>(pending + s_cycles[op]), f == BTS || f == BFS ? a + 2 : a + 4});
        break;
    }
    b.bytes = static_cast<uint16>(halves * 2);
    cache.code.resize(b.code + halves);
    std::memcpy(&cache.code[b.code], ram + phys, b.bytes);
    b.page = static_cast<uint16>(phys >> 12);
    b.page2 = static_cast<uint16>((phys + b.bytes - 1) >> 12);
    codeMark[b.page] = codeMark[b.page2] = 1;
    b.epoch = pageEpoch[b.page];
    b.epoch2 = pageEpoch[b.page2];
    b.wait = Fetch(pc + 4) == 0x8DFC;
    const uint32 head = FastCache::Head(pc), index = static_cast<uint32>(cache.blocks.size());
    b.next = cache.heads[head];
    cache.heads[head] = index;
    cache.blocks.push_back(b);
    return index;
}

// Runs blocks until the dispatcher's stop, or until one it leaves to the interpreter (code outside main RAM); true if it
// ran any
bool SH3::RunFast() {
    if (timing || watching || pageWritten || recording || countInterpreted || stopPc != 0xFFFFFFFFu || !m_nativePages.empty()) {
        return false;
    }
    if (!m_fast) {
        m_fast.reset(new FastCache);
    }
    FastCache &cache = *m_fast;
    static const void *const kLabels[] = {
#define X(name) &&L_##name,
        FAST_OPS(X) FAST_EXTRA(X)
#undef X
    };
    uint32 *const r = R.data();
    uint8 *const mem = ram;
    const FastOp *o;
    bool ran = false;

    const auto read8 = [&](uint32 a) -> uint32 { return IsRam(a) ? mem[a & (kRamSize - 1)] : ReadSlow(a, 1); };
    const auto read16 = [&](uint32 a) -> uint32 {
        if (IsRam(a)) [[likely]] {
            uint16 v;
            std::memcpy(&v, mem + (a & (kRamSize - 2)), 2);
            return __builtin_bswap16(v);
        }
        return ReadSlow(a & ~1u, 2);
    };
    const auto read32 = [&](uint32 a) -> uint32 {
        if (IsRam(a)) [[likely]] {
            uint32 v;
            std::memcpy(&v, mem + (a & (kRamSize - 4)), 4);
            return __builtin_bswap32(v);
        }
        return ReadSlow(a & ~3u, 4);
    };
    const auto write8 = [&](uint32 a, uint32 v) {
        if (IsRam(a)) [[likely]] {
            NoteCodeWrite(a);
            mem[a & (kRamSize - 1)] = static_cast<uint8>(v);
            return;
        }
        WriteSlow(a, static_cast<uint8>(v), 1);
    };
    const auto write16 = [&](uint32 a, uint32 v) {
        if (IsRam(a)) [[likely]] {
            NoteCodeWrite(a);
            const uint16 swapped = __builtin_bswap16(static_cast<uint16>(v));
            std::memcpy(mem + (a & (kRamSize - 2)), &swapped, 2);
            return;
        }
        WriteSlow(a & ~1u, static_cast<uint16>(v), 2);
    };
    const auto write32 = [&](uint32 a, uint32 v) {
        if (IsRam(a)) [[likely]] {
            NoteCodeWrite(a);
            v = __builtin_bswap32(v);
            std::memcpy(mem + (a & (kRamSize - 4)), &v, 4);
            return;
        }
        WriteSlow(a & ~3u, v, 4);
    };
    const auto sx8 = [](uint32 v) { return ops::SignExtend8(v); };
    const auto sx16 = [](uint32 v) { return ops::SignExtend16(v); };

#define GO goto *kLabels[static_cast<uint8>(o->id)]
#define NEXT                                                                                                           \
    do {                                                                                                               \
        ++o;                                                                                                           \
        GO;                                                                                                            \
    } while (0)
#define RN r[o->n]
#define RM r[o->m]
#define COUNT cycles += o->pre

next_block:
    if (cycles >= blockStop || interruptReady || sleeping) [[unlikely]] {
        return ran;
    }
    {
        const uint32 pc = PC;
        if (!IsRam(pc)) [[unlikely]] {
            return ran;
        }
        uint32 index = cache.heads[FastCache::Head(pc)];
        while (index && cache.blocks[index].pc != pc) {
            index = cache.blocks[index].next;
        }
        if (!index) [[unlikely]] {
            index = FastDecode(cache, pc);
            if (!index) {
                return ran;
            }
        }
        FastBlock *b = &cache.blocks[index];
        if (b->epoch != pageEpoch[b->page] || b->epoch2 != pageEpoch[b->page2]) [[unlikely]] {
            if (std::memcmp(&cache.code[b->code], mem + (pc & (kRamSize - 1)), b->bytes) == 0) {
                b->epoch = pageEpoch[b->page];
                b->epoch2 = pageEpoch[b->page2];
            } else {
                // (other code there now: decoded afresh, and found first from here on)
                index = FastDecode(cache, pc);
                b = &cache.blocks[index];
            }
        }
        if (b->wait) [[unlikely]] {
            const NativeBlock block{pc & 0x1FFFFFFFu, 8, nullptr, nullptr};
            Translation wait{};
            wait.block = &block;
            WaitAhead(wait);
        }
        o = &cache.ops[b->ops];
        ran = true;
        interpretedBlocks++;
    }
    GO;

L_MOV: RN = RM; NEXT;
L_ADD: RN += RM; NEXT;
L_ADDC: {
    const uint32 a = RN, s = a + RM, v = s + T;
    RN = v;
    T = (a > s) || (s > v);
    NEXT;
}
L_SUB: RN -= RM; NEXT;
L_SUBC: {
    const uint32 a = RN, s = a - RM, v = s - T;
    RN = v;
    T = (a < s) || (s < v);
    NEXT;
}
L_NEG: RN = 0u - RM; NEXT;
L_NOT: RN = ~RM; NEXT;
L_AND: RN &= RM; NEXT;
L_OR: RN |= RM; NEXT;
L_XOR: RN ^= RM; NEXT;
L_TST: T = (RN & RM) == 0; NEXT;
L_CMPEQ: T = RN == RM; NEXT;
L_CMPHS: T = RN >= RM; NEXT;
L_CMPGE: T = static_cast<sint32>(RN) >= static_cast<sint32>(RM); NEXT;
L_CMPHI: T = RN > RM; NEXT;
L_CMPGT: T = static_cast<sint32>(RN) > static_cast<sint32>(RM); NEXT;
L_CMPPZ: T = static_cast<sint32>(RN) >= 0; NEXT;
L_CMPPL: T = static_cast<sint32>(RN) > 0; NEXT;
L_DT: {
    const uint32 v = RN - 1;
    RN = v;
    T = v == 0;
    NEXT;
}
L_EXTSB: RN = sx8(RM); NEXT;
L_EXTSW: RN = sx16(RM); NEXT;
L_EXTUB: RN = RM & 0xFF; NEXT;
L_EXTUW: RN = RM & 0xFFFF; NEXT;
L_SWAPB: {
    const uint32 v = RM;
    RN = (v & 0xFFFF0000u) | ((v & 0xFF) << 8) | ((v >> 8) & 0xFF);
    NEXT;
}
L_SWAPW: {
    const uint32 v = RM;
    RN = (v << 16) | (v >> 16);
    NEXT;
}
L_XTRCT: RN = (RM << 16) | (RN >> 16); NEXT;
L_MOVT: RN = T; NEXT;
L_SHLL: {
    const uint32 v = RN;
    T = v >> 31;
    RN = v << 1;
    NEXT;
}
L_SHLR: {
    const uint32 v = RN;
    T = v & 1;
    RN = v >> 1;
    NEXT;
}
L_SHAR: {
    const uint32 v = RN;
    T = v & 1;
    RN = static_cast<uint32>(static_cast<sint32>(v) >> 1);
    NEXT;
}
L_ROTL: {
    const uint32 v = RN;
    T = v >> 31;
    RN = (v << 1) | (v >> 31);
    NEXT;
}
L_ROTR: {
    const uint32 v = RN;
    T = v & 1;
    RN = (v >> 1) | (v << 31);
    NEXT;
}
L_ROTCL: {
    const uint32 v = RN;
    RN = (v << 1) | T;
    T = v >> 31;
    NEXT;
}
L_ROTCR: {
    const uint32 v = RN;
    RN = (v >> 1) | (T << 31);
    T = v & 1;
    NEXT;
}
L_SHLL2: RN <<= 2; NEXT;
L_SHLL8: RN <<= 8; NEXT;
L_SHLL16: RN <<= 16; NEXT;
L_SHLR2: RN >>= 2; NEXT;
L_SHLR8: RN >>= 8; NEXT;
L_SHLR16: RN >>= 16; NEXT;
L_SHAD: {
    const sint32 s = static_cast<sint32>(RM), v = static_cast<sint32>(RN);
    RN = s >= 0 ? static_cast<uint32>(v) << (s & 31) : (s & 31) == 0 ? (v < 0 ? 0xFFFFFFFFu : 0) : static_cast<uint32>(v >> ((~s & 31) + 1));
    NEXT;
}
L_SHLD: {
    const sint32 s = static_cast<sint32>(RM);
    const uint32 v = RN;
    RN = s >= 0 ? v << (s & 31) : (s & 31) == 0 ? 0 : v >> ((~s & 31) + 1);
    NEXT;
}
L_MULL: MACL = RN * RM; NEXT;
L_MULSW: MACL = static_cast<uint32>(static_cast<sint32>(static_cast<sint16>(RN)) * static_cast<sint16>(RM)); NEXT;
L_MULUW: MACL = (RN & 0xFFFF) * (RM & 0xFFFF); NEXT;
L_DMULS: {
    const uint64 v = static_cast<uint64>(static_cast<sint64>(static_cast<sint32>(RN)) * static_cast<sint32>(RM));
    MACH = static_cast<uint32>(v >> 32);
    MACL = static_cast<uint32>(v);
    NEXT;
}
L_DMULU: {
    const uint64 v = static_cast<uint64>(RN) * RM;
    MACH = static_cast<uint32>(v >> 32);
    MACL = static_cast<uint32>(v);
    NEXT;
}
L_STS_MACH: RN = MACH; NEXT;
L_STS_MACL: RN = MACL; NEXT;
L_STS_PR: RN = PR; NEXT;
L_LDS_MACH: MACH = RN; NEXT;
L_LDS_MACL: MACL = RN; NEXT;
L_LDS_PR: PR = RN; NEXT;
L_MOV_I: RN = o->imm; NEXT;
L_ADD_I: RN += o->imm; NEXT;
L_CMPEQ_I: T = r[0] == o->imm; NEXT;
L_TST_I: T = (r[0] & o->imm) == 0; NEXT;
L_AND_I: r[0] &= o->imm; NEXT;
L_OR_I: r[0] |= o->imm; NEXT;
L_XOR_I: r[0] ^= o->imm; NEXT;

L_MOVB_L: COUNT; RN = sx8(read8(RM)); NEXT;
L_MOVW_L: COUNT; RN = sx16(read16(RM)); NEXT;
L_MOVL_L: COUNT; RN = read32(RM); NEXT;
L_MOVB_P: {
    COUNT;
    const uint32 a = RM, v = sx8(read8(a));
    RM = a + 1; // (with n == m the value read stays)
    RN = v;
    NEXT;
}
L_MOVW_P: {
    COUNT;
    const uint32 a = RM, v = sx16(read16(a));
    RM = a + 2;
    RN = v;
    NEXT;
}
L_MOVL_P: {
    COUNT;
    const uint32 a = RM, v = read32(a);
    RM = a + 4;
    RN = v;
    NEXT;
}
L_MOVB_L4: COUNT; r[0] = sx8(read8(RM + o->imm)); NEXT;
L_MOVW_L4: COUNT; r[0] = sx16(read16(RM + o->imm)); NEXT;
L_MOVL_L4: COUNT; RN = read32(RM + o->imm); NEXT;
L_MOVB_L0: COUNT; RN = sx8(read8(RM + r[0])); NEXT;
L_MOVW_L0: COUNT; RN = sx16(read16(RM + r[0])); NEXT;
L_MOVL_L0: COUNT; RN = read32(RM + r[0]); NEXT;
L_MOVB_LG: COUNT; r[0] = sx8(read8(GBR + o->imm)); NEXT;
L_MOVW_LG: COUNT; r[0] = sx16(read16(GBR + o->imm)); NEXT;
L_MOVL_LG: COUNT; r[0] = read32(GBR + o->imm); NEXT;
L_MOVB_S: COUNT; write8(RN, RM); NEXT;
L_MOVW_S: COUNT; write16(RN, RM); NEXT;
L_MOVL_S: COUNT; write32(RN, RM); NEXT;
L_MOVB_M: {
    COUNT;
    const uint32 a = RN - 1;
    write8(a, RM);
    RN = a;
    NEXT;
}
L_MOVW_M: {
    COUNT;
    const uint32 a = RN - 2;
    write16(a, RM);
    RN = a;
    NEXT;
}
L_MOVL_M: {
    COUNT;
    const uint32 a = RN - 4;
    write32(a, RM);
    RN = a;
    NEXT;
}
L_MOVB_S4: COUNT; write8(RM + o->imm, r[0]); NEXT;
L_MOVW_S4: COUNT; write16(RM + o->imm, r[0]); NEXT;
L_MOVL_S4: COUNT; write32(RN + o->imm, RM); NEXT;
L_MOVB_S0: COUNT; write8(RN + r[0], RM); NEXT;
L_MOVW_S0: COUNT; write16(RN + r[0], RM); NEXT;
L_MOVL_S0: COUNT; write32(RN + r[0], RM); NEXT;
L_MOVB_SG: COUNT; write8(GBR + o->imm, r[0]); NEXT;
L_MOVW_SG: COUNT; write16(GBR + o->imm, r[0]); NEXT;
L_MOVL_SG: COUNT; write32(GBR + o->imm, r[0]); NEXT;
L_STSL_PR: {
    COUNT;
    const uint32 a = RN - 4;
    write32(a, PR);
    RN = a;
    NEXT;
}
L_LDSL_PR: COUNT; PR = read32(RN); RN += 4; NEXT;
L_ReadW: COUNT; RN = sx16(read16(o->imm)); NEXT;
L_ReadL: COUNT; RN = read32(o->imm); NEXT;
L_Call: COUNT; s_ops[o->imm](*this, static_cast<uint16>(o->imm)); NEXT;
L_Count: COUNT; NEXT;

L_Bt:
    cycles += o->pre + 1u + (T ? ops::kTakenCycles : 0u);
    PC = T ? o->imm : o[1].imm;
    goto next_block;
L_Bf:
    cycles += o->pre + 1u + (T ? 0u : ops::kTakenCycles);
    PC = T ? o[1].imm : o->imm;
    goto next_block;
L_Bts:
    if (!T) {
        cycles += o->pre + 1u;
        PC = o[2].imm;
        goto next_block;
    }
    COUNT;
    PC = o->imm;
    NEXT;
L_Bfs:
    if (T) {
        cycles += o->pre + 1u;
        PC = o[2].imm;
        goto next_block;
    }
    COUNT;
    PC = o->imm;
    NEXT;
L_Bra: COUNT; PC = o->imm; NEXT;
L_Bsr: COUNT; PC = o->imm; PR = o[2].imm; NEXT;
L_Braf: COUNT; PC = o->imm + RN; NEXT;
L_Bsrf: COUNT; PC = o->imm + RN; PR = o->imm; NEXT;
L_Jmp: COUNT; PC = RN; NEXT;
L_Jsr: COUNT; PC = RN; PR = o->imm; NEXT;
L_Rts: COUNT; PC = PR; NEXT;
L_Last: {
    COUNT;
    const uint32 op = o[1].imm;
    PC = at = o->imm;
    branched = false;
    s_ops[op](*this, static_cast<uint16>(op));
    cycles += s_cycles[op];
    if (!branched) {
        PC += 2;
    }
    goto next_block;
}
L_End: COUNT; goto next_block;
L_EndAt: COUNT; PC = o->imm; goto next_block;

#undef GO
#undef NEXT
#undef RN
#undef RM
#undef COUNT
}

} // namespace spelunk
