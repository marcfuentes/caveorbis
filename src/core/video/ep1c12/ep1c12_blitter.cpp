#include "ep1c12_blitter.hpp"
#include "../../common/endian.hpp"
#include <algorithm>

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#elif defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace cave {

u16 Ep1c12Blitter::blend_pixel_ref(u16 src_rgb555, u16 dst_rgb555,
                                   u8 alpha, u8 tint_r, u8 tint_g, u8 tint_b) {
    s32 sr = (src_rgb555 >> 10) & 0x1F;
    s32 sg = (src_rgb555 >> 5)  & 0x1F;
    s32 sb = src_rgb555 & 0x1F;

    // Hardware tinting: 0x20 is neutral (1.0x)
    sr = std::min(31, (sr * tint_r) >> 5);
    sg = std::min(31, (sg * tint_g) >> 5);
    sb = std::min(31, (sb * tint_b) >> 5);

    if (alpha == 0xFF) {
        return static_cast<u16>((sr << 10) | (sg << 5) | sb);
    }
    if (alpha == 0) {
        return dst_rgb555;
    }

    const s32 dr = (dst_rgb555 >> 10) & 0x1F;
    const s32 dg = (dst_rgb555 >> 5)  & 0x1F;
    const s32 db = dst_rgb555 & 0x1F;

    const s32 inv = 255 - alpha;
    const s32 rr = std::min(31, (sr * alpha + dr * inv) >> 8);
    const s32 rg = std::min(31, (sg * alpha + dg * inv) >> 8);
    const s32 rb = std::min(31, (sb * alpha + db * inv) >> 8);
    return static_cast<u16>((rr << 10) | (rg << 5) | rb);
}

void Ep1c12Blitter::execute_command(const Ep1c12BlitCommand& cmd, const u8* ddr_vram, std::size_t vram_size,
                                    u16* fb_rgb555) {
    if (!fb_rgb555 || cmd.width == 0 || cmd.height == 0) return;

    if (cmd.is_fill) {
        for (u32 y = 0; y < cmd.height; ++y) {
            const s32 dy = cmd.dst_y + static_cast<s32>(y);
            if (dy < 0 || dy >= static_cast<s32>(kHeight)) continue;
            for (u32 x = 0; x < cmd.width; ++x) {
                const s32 dx = cmd.dst_x + static_cast<s32>(x);
                if (dx < 0 || dx >= static_cast<s32>(kWidth)) continue;
                u16& dst = fb_rgb555[dy * kWidth + dx];
                dst = (cmd.alpha == 0xFF)
                    ? (cmd.fill_color & 0x7FFFu)
                    : blend_pixel_ref(cmd.fill_color, dst, cmd.alpha, cmd.tint_r, cmd.tint_g, cmd.tint_b);
            }
        }
        return;
    }

    if (!ddr_vram || vram_size == 0) return;
    const u32 stride = (cmd.stride > 0) ? cmd.stride : cmd.width;

    for (u32 y = 0; y < cmd.height; ++y) {
        const s32 dy = cmd.dst_y + static_cast<s32>(y);
        if (dy < 0 || dy >= static_cast<s32>(kHeight)) continue;
        const u32 sy = cmd.flip_y ? (cmd.height - 1 - y) : y;

        for (u32 x = 0; x < cmd.width; ++x) {
            const s32 dx = cmd.dst_x + static_cast<s32>(x);
            if (dx < 0 || dx >= static_cast<s32>(kWidth)) continue;
            const u32 sx = cmd.flip_x ? (cmd.width - 1 - x) : x;

            const std::size_t ofs = (cmd.src_addr + (sy * stride + sx) * 2u) % vram_size;
            const u16 src = read_be16(ddr_vram + ofs);
            if (cmd.transparent && (src & 0x8000u) == 0 && src == 0) continue;

            u16& dst = fb_rgb555[dy * kWidth + dx];
            dst = blend_pixel_ref(src, dst, cmd.alpha, cmd.tint_r, cmd.tint_g, cmd.tint_b);
        }
    }
}

void Ep1c12Blitter::execute_command_simd(const Ep1c12BlitCommand& cmd, const u8* ddr_vram, std::size_t vram_size,
                                         u16* fb_rgb555) {
    if (!fb_rgb555 || cmd.width == 0 || cmd.height == 0) return;

#if defined(__x86_64__) || defined(_M_X64)
    // Fast 128-bit SSE4.2+VEX opaque fill (8 pixels per iteration)
    if (cmd.is_fill && cmd.alpha == 0xFF && cmd.dst_x >= 0 &&
        cmd.dst_x + static_cast<s32>(cmd.width) <= static_cast<s32>(kWidth)) {
        const __m128i vcol = _mm_set1_epi16(static_cast<s16>(cmd.fill_color & 0x7FFFu));
        for (u32 y = 0; y < cmd.height; ++y) {
            const s32 dy = cmd.dst_y + static_cast<s32>(y);
            if (dy < 0 || dy >= static_cast<s32>(kHeight)) continue;
            u16* row = fb_rgb555 + dy * kWidth + cmd.dst_x;
            u32 x = 0;
            for (; x + 8 <= cmd.width; x += 8) {
                _mm_storeu_si128(reinterpret_cast<__m128i*>(row + x), vcol);
            }
            for (; x < cmd.width; ++x) {
                row[x] = cmd.fill_color & 0x7FFFu;
            }
        }
        return;
    }

    if (!cmd.is_fill && ddr_vram && vram_size > 0 && !cmd.flip_x && !cmd.flip_y &&
        cmd.dst_x >= 0 && cmd.dst_x + static_cast<s32>(cmd.width) <= static_cast<s32>(kWidth) &&
        cmd.alpha > 0) {
        const u32 stride = (cmd.stride > 0) ? cmd.stride : cmd.width;
        const std::size_t max_ofs = cmd.src_addr + (static_cast<std::size_t>(cmd.height - 1) * stride + cmd.width) * 2u;
        if (max_ofs <= vram_size) {
            const __m128i bswap_mask = _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
            const __m128i vmask5 = _mm_set1_epi16(0x001F);
            const __m128i vmask15 = _mm_set1_epi16(0x7FFF);
            const __m128i vzero = _mm_setzero_si128();
            const bool neutral_tint = (cmd.tint_r == 0x20 && cmd.tint_g == 0x20 && cmd.tint_b == 0x20);
            const bool opaque_alpha = (cmd.alpha == 0xFF);
            const __m128i vtintr = _mm_set1_epi16(cmd.tint_r);
            const __m128i vtintg = _mm_set1_epi16(cmd.tint_g);
            const __m128i vtintb = _mm_set1_epi16(cmd.tint_b);
            const __m128i valpha = _mm_set1_epi16(cmd.alpha);
            const __m128i vinv = _mm_set1_epi16(255 - cmd.alpha);

            for (u32 y = 0; y < cmd.height; ++y) {
                const s32 dy = cmd.dst_y + static_cast<s32>(y);
                if (dy < 0 || dy >= static_cast<s32>(kHeight)) continue;
                const u8* src_row = ddr_vram + cmd.src_addr + static_cast<std::size_t>(y) * stride * 2u;
                u16* dst_row = fb_rgb555 + dy * kWidth + cmd.dst_x;
                u32 x = 0;
                for (; x + 8 <= cmd.width; x += 8) {
                    const __m128i raw = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src_row + x * 2u));
                    const __m128i vsrc = _mm_shuffle_epi8(raw, bswap_mask);
                    const __m128i vsrc15 = _mm_and_si128(vsrc, vmask15);

                    __m128i out = vsrc15;
                    if (neutral_tint && opaque_alpha && !cmd.transparent) {
                        // Kernel 1: Opaque copy
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_row + x), out);
                        continue;
                    }

                    const __m128i vdst = _mm_loadu_si128(reinterpret_cast<const __m128i*>(dst_row + x));
                    if (!neutral_tint || !opaque_alpha) {
                        // Kernel 3 & 4: Unpack 5-bit R/G/B, apply tint (0x20 neutral) & 8-bit alpha
                        __m128i sr = _mm_and_si128(_mm_srli_epi16(vsrc15, 10), vmask5);
                        __m128i sg = _mm_and_si128(_mm_srli_epi16(vsrc15, 5), vmask5);
                        __m128i sb = _mm_and_si128(vsrc15, vmask5);

                        if (!neutral_tint) {
                            sr = _mm_min_epi16(_mm_srli_epi16(_mm_mullo_epi16(sr, vtintr), 5), vmask5);
                            sg = _mm_min_epi16(_mm_srli_epi16(_mm_mullo_epi16(sg, vtintg), 5), vmask5);
                            sb = _mm_min_epi16(_mm_srli_epi16(_mm_mullo_epi16(sb, vtintb), 5), vmask5);
                        }

                        if (!opaque_alpha) {
                            const __m128i dr = _mm_and_si128(_mm_srli_epi16(vdst, 10), vmask5);
                            const __m128i dg = _mm_and_si128(_mm_srli_epi16(vdst, 5), vmask5);
                            const __m128i db = _mm_and_si128(vdst, vmask5);

                            sr = _mm_min_epi16(_mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(sr, valpha), _mm_mullo_epi16(dr, vinv)), 8), vmask5);
                            sg = _mm_min_epi16(_mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(sg, valpha), _mm_mullo_epi16(dg, vinv)), 8), vmask5);
                            sb = _mm_min_epi16(_mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(sb, valpha), _mm_mullo_epi16(db, vinv)), 8), vmask5);
                        }

                        out = _mm_or_si128(_mm_slli_epi16(sr, 10), _mm_or_si128(_mm_slli_epi16(sg, 5), sb));
                    }

                    if (cmd.transparent) {
                        // Kernel 2: Transparent mask (src == 0 -> keep dst)
                        const __m128i transp_mask = _mm_cmpeq_epi16(vsrc, vzero);
                        out = _mm_blendv_epi8(out, vdst, transp_mask);
                    }
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_row + x), out);
                }
                for (; x < cmd.width; ++x) {
                    const u16 src = read_be16(src_row + x * 2u);
                    if (cmd.transparent && (src & 0x8000u) == 0 && src == 0) continue;
                    dst_row[x] = blend_pixel_ref(src, dst_row[x], cmd.alpha, cmd.tint_r, cmd.tint_g, cmd.tint_b);
                }
            }
            return;
        }
    }
#elif defined(__aarch64__)
    if (cmd.is_fill && cmd.alpha == 0xFF && cmd.dst_x >= 0 &&
        cmd.dst_x + static_cast<s32>(cmd.width) <= static_cast<s32>(kWidth)) {
        const uint16x8_t vcol = vdupq_n_u16(cmd.fill_color & 0x7FFFu);
        for (u32 y = 0; y < cmd.height; ++y) {
            const s32 dy = cmd.dst_y + static_cast<s32>(y);
            if (dy < 0 || dy >= static_cast<s32>(kHeight)) continue;
            u16* row = fb_rgb555 + dy * kWidth + cmd.dst_x;
            u32 x = 0;
            for (; x + 8 <= cmd.width; x += 8) {
                vst1q_u16(row + x, vcol);
            }
            for (; x < cmd.width; ++x) {
                row[x] = cmd.fill_color & 0x7FFFu;
            }
        }
        return;
    }

    if (!cmd.is_fill && ddr_vram && vram_size > 0 && !cmd.flip_x && !cmd.flip_y &&
        cmd.dst_x >= 0 && cmd.dst_x + static_cast<s32>(cmd.width) <= static_cast<s32>(kWidth) &&
        cmd.alpha > 0) {
        const u32 stride = (cmd.stride > 0) ? cmd.stride : cmd.width;
        const std::size_t max_ofs = cmd.src_addr + (static_cast<std::size_t>(cmd.height - 1) * stride + cmd.width) * 2u;
        if (max_ofs <= vram_size) {
            const uint16x8_t vmask5 = vdupq_n_u16(0x001Fu);
            const uint16x8_t vmask15 = vdupq_n_u16(0x7FFFu);
            const bool neutral_tint = (cmd.tint_r == 0x20 && cmd.tint_g == 0x20 && cmd.tint_b == 0x20);
            const bool opaque_alpha = (cmd.alpha == 0xFF);
            const uint16x8_t vtintr = vdupq_n_u16(cmd.tint_r);
            const uint16x8_t vtintg = vdupq_n_u16(cmd.tint_g);
            const uint16x8_t vtintb = vdupq_n_u16(cmd.tint_b);
            const uint16x8_t valpha = vdupq_n_u16(cmd.alpha);
            const uint16x8_t vinv = vdupq_n_u16(255 - cmd.alpha);

            for (u32 y = 0; y < cmd.height; ++y) {
                const s32 dy = cmd.dst_y + static_cast<s32>(y);
                if (dy < 0 || dy >= static_cast<s32>(kHeight)) continue;
                const u8* src_row = ddr_vram + cmd.src_addr + static_cast<std::size_t>(y) * stride * 2u;
                u16* dst_row = fb_rgb555 + dy * kWidth + cmd.dst_x;
                u32 x = 0;
                for (; x + 8 <= cmd.width; x += 8) {
                    const uint8x16_t raw = vld1q_u8(src_row + x * 2u);
                    const uint16x8_t vsrc = vreinterpretq_u16_u8(vrev16q_u8(raw));
                    const uint16x8_t vsrc15 = vandq_u16(vsrc, vmask15);

                    uint16x8_t out = vsrc15;
                    if (neutral_tint && opaque_alpha && !cmd.transparent) {
                        vst1q_u16(dst_row + x, out);
                        continue;
                    }

                    const uint16x8_t vdst = vld1q_u16(dst_row + x);
                    if (!neutral_tint || !opaque_alpha) {
                        uint16x8_t sr = vandq_u16(vshrq_n_u16(vsrc15, 10), vmask5);
                        uint16x8_t sg = vandq_u16(vshrq_n_u16(vsrc15, 5), vmask5);
                        uint16x8_t sb = vandq_u16(vsrc15, vmask5);

                        if (!neutral_tint) {
                            sr = vminq_u16(vshrq_n_u16(vmulq_u16(sr, vtintr), 5), vmask5);
                            sg = vminq_u16(vshrq_n_u16(vmulq_u16(sg, vtintg), 5), vmask5);
                            sb = vminq_u16(vshrq_n_u16(vmulq_u16(sb, vtintb), 5), vmask5);
                        }

                        if (!opaque_alpha) {
                            const uint16x8_t dr = vandq_u16(vshrq_n_u16(vdst, 10), vmask5);
                            const uint16x8_t dg = vandq_u16(vshrq_n_u16(vdst, 5), vmask5);
                            const uint16x8_t db = vandq_u16(vdst, vmask5);

                            sr = vminq_u16(vshrq_n_u16(vaddq_u16(vmulq_u16(sr, valpha), vmulq_u16(dr, vinv)), 8), vmask5);
                            sg = vminq_u16(vshrq_n_u16(vaddq_u16(vmulq_u16(sg, valpha), vmulq_u16(dg, vinv)), 8), vmask5);
                            sb = vminq_u16(vshrq_n_u16(vaddq_u16(vmulq_u16(sb, valpha), vmulq_u16(db, vinv)), 8), vmask5);
                        }

                        out = vorrq_u16(vshlq_n_u16(sr, 10), vorrq_u16(vshlq_n_u16(sg, 5), sb));
                    }

                    if (cmd.transparent) {
                        const uint16x8_t transp_mask = vceqzq_u16(vsrc);
                        out = vbslq_u16(transp_mask, vdst, out);
                    }
                    vst1q_u16(dst_row + x, out);
                }
                for (; x < cmd.width; ++x) {
                    const u16 src = read_be16(src_row + x * 2u);
                    if (cmd.transparent && (src & 0x8000u) == 0 && src == 0) continue;
                    dst_row[x] = blend_pixel_ref(src, dst_row[x], cmd.alpha, cmd.tint_r, cmd.tint_g, cmd.tint_b);
                }
            }
            return;
        }
    }
#endif
    execute_command(cmd, ddr_vram, vram_size, fb_rgb555);
}

} // namespace cave
