#pragma once
#include "ep1c12_frontend.hpp"
#include <vector>

namespace cave {

class Ep1c12Blitter {
public:
    static constexpr u32 kWidth = 320;
    static constexpr u32 kHeight = 240;

    // Pixel-exact reference blending (neutral tint = 0x20, 8-bit alpha)
    static u16 blend_pixel_ref(u16 src_rgb555, u16 dst_rgb555,
                               u8 alpha, u8 tint_r, u8 tint_g, u8 tint_b);

    void execute_command(const Ep1c12BlitCommand& cmd, const u8* ddr_vram, std::size_t vram_size,
                         u16* fb_rgb555);

    // SIMD SSE4.2+VEX fast path (processes 8 pixels per iteration on x86-64 / Jaguar)
    void execute_command_simd(const Ep1c12BlitCommand& cmd, const u8* ddr_vram, std::size_t vram_size,
                              u16* fb_rgb555);
};

} // namespace cave
