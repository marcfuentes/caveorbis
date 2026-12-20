#include "core/cpu/m68k/m68k.hpp"
#include "z80/z80.h"
#include <cstdio>
#include <initializer_list>

namespace {
uint8_t m_mem[256]{};
uint8_t m_r8(void*, uint32_t a) { return m_mem[a & 255]; }
uint16_t m_r16(void*, uint32_t a) { return (uint16_t)((m_mem[a & 255] << 8) | m_mem[(a + 1) & 255]); }
uint32_t m_r32(void*, uint32_t a) { return ((uint32_t)m_r16(nullptr, a) << 16) | m_r16(nullptr, a + 2); }
void m_w8(void*, uint32_t a, uint8_t v) { m_mem[a & 255] = v; }
void m_w16(void*, uint32_t a, uint16_t v) { m_w8(nullptr, a, (uint8_t)(v >> 8)); m_w8(nullptr, a + 1, (uint8_t)v); }
void m_w32(void*, uint32_t a, uint32_t v) { m_w16(nullptr, a, (uint16_t)(v >> 16)); m_w16(nullptr, a + 2, (uint16_t)v); }

uint8_t z_mem[64] = { 0x3E, 0x42, 0x76 }; // LD A, 0x42; HALT
uint8_t z_r(void*, uint16_t a) { return z_mem[a & 63]; }
void z_w(void*, uint16_t a, uint8_t v) { z_mem[a & 63] = v; }

// Runs a program at address 64 until STOP and returns the CPU
m68k_state_t run_program(const std::initializer_list<uint16_t>& ops) {
    m68k_state_t m{};
    m68k_init(&m);
    m.read8 = m_r8; m.read16 = m_r16; m.read32 = m_r32;
    m.write8 = m_w8; m.write16 = m_w16; m.write32 = m_w32;
    m.a[7] = 60;
    uint32_t a = 64;
    for (uint16_t op : ops) { m_mem[a++] = (uint8_t)(op >> 8); m_mem[a++] = (uint8_t)op; }
    m_mem[a++] = 0x4E; m_mem[a++] = 0x72; m_mem[a++] = 0x27; m_mem[a++] = 0x00; // STOP #$2700
    m.pc = 64;
    m68k_execute(&m, 2000);
    return m;
}

bool check(bool ok, const char* what) {
    if (!ok) std::printf("FAIL test_m68k: %s\n", what);
    return ok;
}

bool run_m68k_flag_tests() {
    bool ok = true;
    // MOVEQ #1,D0; CMPI.W #2,D0; SCS D1; SGT D2  (1 < 2 unsigned: carry is set)
    auto m = run_program({0x7001, 0x0C40, 0x0002, 0x55C1, 0x5EC2});
    ok &= check((m.d[1] & 0xFF) == 0xFF && (m.d[2] & 0xFF) == 0, "CMP does not update the carry");
    // MOVE.L #$FFFFFFFF,D0; MOVEQ #1,D1; MOVEQ #0,D2; ADD.L D1,D0; ADDX.L D2,D2 -> D2 = 1
    m = run_program({0x203C, 0xFFFF, 0xFFFF, 0x7201, 0x7400, 0xD081, 0xD582});
    ok &= check(m.d[0] == 0 && m.d[2] == 1, "ADD/ADDX does not propagate X");
    // MOVEQ #$19,D0; MOVEQ #$28,D1; ABCD D1,D0 -> 47 BCD
    m = run_program({0x7019, 0x7228, 0xC101});
    ok &= check((m.d[0] & 0xFF) == 0x47, "ABCD");
    // MOVEQ #-7,D0; DIVS #2,D0 -> quotient -3, remainder -1
    m = run_program({0x70F9, 0x81FC, 0x0002});
    ok &= check(m.d[0] == 0xFFFFFFFDu, "DIVS");
    // MOVEQ #-128,D0; ASL.B #1,D0; SVS D1; SCS D2
    m = run_program({0x7080, 0xE300, 0x59C1, 0x55C2});
    ok &= check((m.d[1] & 0xFF) == 0xFF && (m.d[2] & 0xFF) == 0xFF, "ASL without V/C");
    // MOVEQ #2,D0; loop: ADDQ.L #1,D1; DBF D0,loop -> 3 iterations
    m = run_program({0x7002, 0x5281, 0x51C8, 0xFFFC});
    ok &= check(m.d[1] == 3, "DBF");
    // BSR.S to a subroutine with RTS
    m = run_program({0x6102, 0x6004, 0x7255, 0x4E75, 0x7401});
    ok &= check(m.d[1] == 0x55 && m.d[2] == 1 && m.a[7] == 60, "BSR/RTS");
    return ok;
}
} // namespace

int run_m68k_z80_tests() {
    m68k_state_t m{};
    m68k_init(&m);
    m.read8 = m_r8; m.read16 = m_r16; m.read32 = m_r32;
    m.write8 = m_w8; m.write16 = m_w16; m.write32 = m_w32;
    // MOVEQ #42, D0 (0x702A)
    m_mem[16] = 0x70; m_mem[17] = 0x2A;
    m.pc = 16;
    m68k_execute(&m, 4);
    if (m.d[0] != 42) {
        std::printf("FAIL test_m68k: expected D0=42, got %u\n", m.d[0]);
        return 1;
    }

    // Test extended 68000 opcodes (M4): MOVEQ #7, D1 (7207), EXG D0, D1 (C141), EOR.L D1, D0 (B380), ST D2 (50C2)
    {
        const uint16_t ops[] = { 0x7207, 0xC141, 0xB380, 0x50C2 };
        for (int i = 0; i < 4; ++i) {
            m_mem[32 + i * 2] = (uint8_t)(ops[i] >> 8);
            m_mem[32 + i * 2 + 1] = (uint8_t)(ops[i] & 0xFF);
        }
        m.pc = 32;
        m68k_execute(&m, 30);
        // D0 was 42, D1 became 7 -> EXG -> D0=7, D1=42 -> EOR.L D1, D0 -> D0=7^42=45 -> ST D2 -> D2 low byte 0xFF
        if (m.d[0] != (7u ^ 42u) || m.d[1] != 42u || (m.d[2] & 0xFFu) != 0xFFu) {
            std::printf("FAIL test_m68k: extended 68k ops mismatch (D0=%u D1=%u D2=0x%02X)\n",
                        m.d[0], m.d[1], m.d[2] & 0xFFu);
            return 1;
        }
    }

    if (!run_m68k_flag_tests()) return 1;

    z80_state_t z{};
    z80_init(&z);
    z80_reset(&z);
    z.read_mem = z_r;
    z.write_mem = z_w;
    z80_execute(&z, 20);
    if ((z.af >> 8) != 0x42 || z.halted != 1) {
        std::printf("FAIL test_z80: expected A=0x42 and halted=1\n");
        return 1;
    }

    std::printf("PASS test_m68k_z80\n");
    return 0;
}
