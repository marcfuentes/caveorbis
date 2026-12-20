#include "../src/core/video/ep1c12/ep1c12_blitter.hpp"
#include "../src/core/video/ep1c12/ep1c12_frontend.hpp"
#include "../src/core/common/serial_eeprom.hpp"
#include <cstdio>
#include <vector>

int run_ep1c12_tests() {
    // Hardware neutral tint = 0x20 (not 0x1F)
    const cave::u16 white = 0x7FFF;
    const cave::u16 out_neutral = cave::Ep1c12Blitter::blend_pixel_ref(white, 0, 0xFF, 0x20, 0x20, 0x20);
    if (out_neutral != white) {
        std::printf("FAIL test_ep1c12: neutral tint 0x20 modified white pixel: 0x%04X\n", out_neutral);
        return 1;
    }

    // 50% alpha blend
    const cave::u16 half = cave::Ep1c12Blitter::blend_pixel_ref(white, 0, 0x80, 0x20, 0x20, 0x20);
    const cave::u32 r = (half >> 10) & 0x1F;
    if (r < 14 || r > 16) {
        std::printf("FAIL test_ep1c12: 50%% alpha R expected ~15, got %u\n", r);
        return 1;
    }

    // Fill command SIMD vs Ref
    std::vector<cave::u16> fb_ref(320 * 240, 0);
    std::vector<cave::u16> fb_simd(320 * 240, 0);
    cave::Ep1c12Blitter blitter;
    cave::Ep1c12BlitCommand cmd{};
    cmd.is_fill = true;
    cmd.fill_color = 0x1234;
    cmd.dst_x = 16;
    cmd.dst_y = 16;
    cmd.width = 64;
    cmd.height = 32;
    blitter.execute_command(cmd, nullptr, 0, fb_ref.data());
    blitter.execute_command_simd(cmd, nullptr, 0, fb_simd.data());

    if (fb_ref != fb_simd) {
        std::printf("FAIL test_ep1c12: SIMD fill mismatch vs reference\n");
        return 1;
    }

    // Verify all 4 SIMD kernels bit-for-bit against reference (opaque, transparent, tint, 8-bit alpha)
    {
        std::vector<cave::u8> vram(64 * 1024, 0);
        for (cave::u32 i = 0; i < 64 * 32; ++i) {
            const cave::u16 px = (i % 7 == 0) ? 0x0000 : static_cast<cave::u16>(((i * 37) & 0x7FFF) | 0x0421);
            vram[i * 2] = static_cast<cave::u8>(px >> 8);
            vram[i * 2 + 1] = static_cast<cave::u8>(px & 0xFF);
        }

        struct Case {
            const char* name;
            bool transparent;
            cave::u8 alpha;
            cave::u8 tr, tg, tb;
        };
        const Case cases[] = {
            { "Kernel 1 (Opaque)",      false, 0xFF, 0x20, 0x20, 0x20 },
            { "Kernel 2 (Transparent)", true,  0xFF, 0x20, 0x20, 0x20 },
            { "Kernel 3 (Tint)",        true,  0xFF, 0x18, 0x28, 0x10 },
            { "Kernel 4 (Alpha 8-bit)", true,  0x80, 0x1A, 0x24, 0x1E },
        };

        for (const auto& tc : cases) {
            std::fill(fb_ref.begin(), fb_ref.end(), 0x294A);
            std::fill(fb_simd.begin(), fb_simd.end(), 0x294A);
            cave::Ep1c12BlitCommand scmd{};
            scmd.src_addr = 0;
            scmd.dst_x = 10;
            scmd.dst_y = 20;
            scmd.width = 53; // Intentionally non-multiple of 8 to test tail loop too
            scmd.height = 19;
            scmd.stride = 64;
            scmd.transparent = tc.transparent;
            scmd.alpha = tc.alpha;
            scmd.tint_r = tc.tr;
            scmd.tint_g = tc.tg;
            scmd.tint_b = tc.tb;

            blitter.execute_command(scmd, vram.data(), vram.size(), fb_ref.data());
            blitter.execute_command_simd(scmd, vram.data(), vram.size(), fb_simd.data());
            if (fb_ref != fb_simd) {
                std::printf("FAIL test_ep1c12: SIMD %s bit-for-bit mismatch vs reference\n", tc.name);
                return 1;
            }
        }
    }

    // Test EP1C12 End-of-List IRQ exact cycle firing
    {
        cave::Ep1c12Frontend front;
        front.reset();
        cave::Ep1c12BlitCommand bcmd{};
        bcmd.width = 16;
        bcmd.height = 16;
        front.submit_command(bcmd, cave::SlowdownMode::AuthenticHardware);
        const cave::u32 total_busy = front.busy_cycles_remaining();
        if (total_busy == 0 || !front.is_busy()) {
            std::printf("FAIL test_ep1c12: frontend should be busy after submit\n");
            return 1;
        }
        front.advance_cycles(total_busy - 1);
        if (front.consume_irq() || !front.is_busy()) {
            std::printf("FAIL test_ep1c12: IRQ fired prematurely at cycle %u\n", total_busy - 1);
            return 1;
        }
        front.advance_cycles(1);
        if (front.is_busy() || !front.consume_irq()) {
            std::printf("FAIL test_ep1c12: IRQ did not fire at exact end-of-list cycle\n");
            return 1;
        }
    }

    // Test SerialEeprom93C46 EWEN -> WRITE -> READ
    {
        cave::SerialEeprom93C46 ee;
        ee.reset();
        ee.clear_memory();
        auto send_bits = [&](cave::u32 val, int bits) {
            for (int b = bits - 1; b >= 0; --b) {
                const bool di = ((val >> b) & 1u) != 0;
                ee.write_lines(true, false, di);
                ee.write_lines(true, true, di);
            }
        };
        // EWEN: start(1) + 00 + 11xxxx (9 bits: 0x130)
        send_bits(0x130u, 9);
        ee.write_lines(false, false, false);
        // WRITE addr 5: start(1) + 01 + 000101 (0x145) + 0xA55A
        send_bits(0x145u, 9);
        send_bits(0xA55Au, 16);
        ee.write_lines(false, false, false);
        if (ee.word(5) != 0xA55Au) {
            std::printf("FAIL test_ep1c12: EEPROM write failed, got 0x%04X\n", ee.word(5));
            return 1;
        }
        // READ addr 5: start(1) + 10 + 000101 (0x185)
        send_bits(0x185u, 9);
        cave::u16 read_val = 0;
        for (int b = 0; b < 16; ++b) {
            ee.write_lines(true, false, false);
            ee.write_lines(true, true, false);
            read_val = static_cast<cave::u16>((read_val << 1) | (ee.read_do() ? 1u : 0u));
        }
        ee.write_lines(false, false, false);
        if (read_val != 0xA55Au) {
            std::printf("FAIL test_ep1c12: EEPROM serial read failed, got 0x%04X\n", read_val);
            return 1;
        }
    }

    std::printf("PASS test_ep1c12\n");
    return 0;
}
