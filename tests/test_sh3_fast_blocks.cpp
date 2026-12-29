// The SH-3's decoded blocks (third_party/spelunkomp/runtime/fast_blocks.cpp) against the interpreter: random programs
// run both ways must leave the same registers, cycles and memory. A block that writes over itself as it runs goes on with
// its old code when decoded (as spelunkomp's translations do), so programs that write over their own code are left out.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wshadow"
#include "../third_party/spelunkomp/machine/sh3.h"
#pragma clang diagnostic ignored "-Wundefined-inline"
#include "../third_party/spelunkomp/machine/sh3_ops.h"
#pragma clang diagnostic pop
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

namespace {

using spelunk::SH3;
using std::uint16_t;
using std::uint32_t;
using std::uint64_t;

constexpr uint32_t kCode = 0x0C010000u, kData = 0x0C400000u;
constexpr uint32_t kHalves = 3000;

// What the CPU reads outside main RAM depends on the address and on the cycle it is read at, so a cycle count that is
// wrong in the middle of a block shows
struct TestBus final : spelunk::Bus {
    SH3* cpu = nullptr;
    uint64_t seen = 0;
    uint32_t Read(uint32_t a, unsigned size) override {
        seen = seen * 31 + a + cpu->cycles;
        return static_cast<uint32_t>((a ^ cpu->cycles) * 2654435761u) & (size == 4 ? 0xFFFFFFFFu : (1u << (size * 8)) - 1);
    }
    void Write(uint32_t a, uint32_t v, unsigned size) override { seen = seen * 31 + a + v + size + cpu->cycles; }
    uint16_t Fetch(uint32_t) override { return 0x0009; }
};

struct Machine {
    explicit Machine(bool decoded) {
        bus.cpu = cpu.get();
        cpu->bus = &bus;
        cpu->ram = ram.data();
        cpu->mode = SH3::Mode::Native;
        cpu->timing = false;
        cpu->fastBlocks = decoded;
    }
    std::vector<unsigned char> ram = std::vector<unsigned char>(SH3::kRamSize, 0);
    TestBus bus;
    std::unique_ptr<SH3> cpu = std::make_unique<SH3>();
};

void put(std::vector<unsigned char>& ram, uint32_t a, uint16_t op) {
    a &= SH3::kRamSize - 1;
    ram[a] = static_cast<unsigned char>(op >> 8);
    ram[a + 1] = static_cast<unsigned char>(op);
}

// Straight code of any instruction that neither branches nor stops, with branches of every shape strewn through it that
// stay inside the program
std::vector<uint16_t> make_program(std::mt19937& rng) {
    using namespace spelunk::ops;
    std::vector<uint16_t> p;
    const auto any = [&](bool slot) {
        for (;;) {
            const auto op = static_cast<uint16_t>(rng());
            const auto f = SH3::s_ops[op];
            if (f == ILLEGAL || f == TRAPA || f == SLEEP || f == LDC_SR || f == LDCL_SR || f == RTE) continue;
            if (f == BRA || f == BSR || f == BRAF || f == BSRF || f == JMP || f == JSR || f == RTS || f == BT || f == BF ||
                f == BTS || f == BFS) continue;
            // (the registers the program leans on: r14 for data, r15 for the stack; the bank stays put)
            const unsigned n = (op >> 8) & 15;
            if (slot && (f == MOVA)) continue;
            if (n >= 13) continue;
            return op;
        }
    };
    while (p.size() < kHalves) {
        const unsigned kind = rng() % 16;
        const auto forward = static_cast<uint16_t>(2 + rng() % 20);
        if (kind == 0) { p.push_back(static_cast<uint16_t>((rng() & 1 ? 0x8900 : 0x8B00) | forward)); }                       // bt, bf
        else if (kind == 1) { p.push_back(static_cast<uint16_t>((rng() & 1 ? 0x8D00 : 0x8F00) | forward)); p.push_back(any(true)); } // bt/s, bf/s
        else if (kind == 2) { p.push_back(static_cast<uint16_t>((rng() & 1 ? 0xA000 : 0xB000) | forward)); p.push_back(any(true)); } // bra, bsr
        else if (kind == 3) { // mov #d,r13; braf, bsrf r13
            p.push_back(static_cast<uint16_t>(0xED00 | (forward * 2)));
            p.push_back(rng() & 1 ? 0x0D23 : 0x0D03);
            p.push_back(any(true));
        } else if (kind == 4) { // mova; mov r0,r13; jmp, jsr @r13, or lds r13,pr; rts
            while (p.size() % 2) p.push_back(0x0009);
            p.push_back(static_cast<uint16_t>(0xC700 | (4 + rng() % 8)));
            p.push_back(0x6D03);
            const unsigned way = rng() % 3;
            if (way == 2) { p.push_back(0x4D2A); p.push_back(0x000B); } else p.push_back(way ? 0x4D2B : 0x4D0B);
            p.push_back(any(true));
        } else if (kind < 7) { // a register pointed at data in main RAM again
            const unsigned n = rng() % 13;
            p.push_back(static_cast<uint16_t>(0x6003 | (n << 8) | (14 << 4)));
        } else {
            for (unsigned i = rng() % 6; i--;) p.push_back(any(false));
        }
    }
    return p;
}

} // namespace

int run_sh3_fast_blocks_tests() {
    // (kept from one program to the next: code loaded over other code must be noticed)
    auto step_machine = std::make_unique<Machine>(false), fast_machine = std::make_unique<Machine>(true);
    std::mt19937 rng(20261225);
    int compared = 0;
    for (int seed = 0; seed < 300; ++seed) {
        const std::vector<uint16_t> program = make_program(rng);
        Machine &step = *step_machine, &fast = *fast_machine;
        std::vector<uint32_t> regs(24);
        for (auto& r : regs) r = rng() % 4 ? kData + (rng() & 0xFFFFF) : rng();
        for (Machine* m : {&step, &fast}) {
            for (uint32_t i = 0; i < program.size() + 200; ++i) {
                // (past its end: back to the start, whichever halfword it comes in at)
                const uint16_t op = i < program.size() ? program[i] : (i % 2 ? 0x0009 : 0xAFFE);
                put(m->ram, kCode + i * 2, op);
            }
            m->cpu->NoteRamWrite(kCode, static_cast<uint32_t>((program.size() + 200) * 2));
            SH3& c = *m->cpu;
            for (unsigned i = 0; i < 16; ++i) c.R[i] = regs[i];
            c.R[14] = c.R[15] = kData + 0x80000;
            c.GBR = kData;
            c.PC = kCode;
            c.Run(c.cycles + 6000);
        }
        bool rewritten = false;
        for (uint32_t i = 0; i < program.size(); ++i) {
            const uint32_t at = (kCode + i * 2) & (SH3::kRamSize - 1);
            rewritten = rewritten || (step.ram[at] << 8 | step.ram[at + 1]) != program[i];
        }
        if (rewritten) {
            step_machine = std::make_unique<Machine>(false);
            fast_machine = std::make_unique<Machine>(true);
            continue;
        }
        const SH3 &a = *step.cpu, &b = *fast.cpu;
        if (a.R != b.R || a.PC != b.PC || a.PR != b.PR || a.T != b.T || a.sr != b.sr || a.MACH != b.MACH || a.MACL != b.MACL ||
            a.GBR != b.GBR || a.cycles != b.cycles || step.bus.seen != fast.bus.seen || step.ram != fast.ram) {
            std::printf("FAIL test_sh3_fast_blocks: program %d differs (pc %08X / %08X, cycles %llu / %llu)\n", seed, a.PC, b.PC,
                        static_cast<unsigned long long>(a.cycles), static_cast<unsigned long long>(b.cycles));
            return 1;
        }
        ++compared;
    }
    if (compared < 200) { std::printf("FAIL test_sh3_fast_blocks: only %d programs compared\n", compared); return 1; }
    std::printf("PASS test_sh3_fast_blocks (%d programs compared)\n", compared);
    return 0;
}
