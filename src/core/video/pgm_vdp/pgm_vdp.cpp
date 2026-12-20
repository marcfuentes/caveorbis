#include "pgm_vdp.hpp"

namespace cave {

void PgmVdp::init(const u8* tile_rom, std::size_t tile_sz, const u8* spr_rom, std::size_t spr_sz) {
    tile_rom_ = tile_rom;
    tile_sz_ = tile_sz;
    spr_rom_ = spr_rom;
    spr_sz_ = spr_sz;
}

void PgmVdp::render_frame(const u16* pal_ram, const u32* bg_vram, const u32* tx_vram,
                          const u16* spr_ram, u16* out_rgb555) {
    if (!out_rgb555) return;
    const u16 bg_col = pal_ram ? (pal_ram[0] & 0x7FFFu) : 0;
    for (u32 i = 0; i < kWidth * kHeight; ++i) {
        out_rgb555[i] = bg_col;
    }

    // Layer 1: 32x32 5bpp scrolling background tilemap
    if (bg_vram && tile_rom_ && tile_sz_ > 0 && pal_ram) {
        for (u32 ty = 0; ty < 7; ++ty) {
            for (u32 tx = 0; tx < 14; ++tx) {
                const u32 entry = bg_vram[ty * 32 + tx];
                const u32 code = entry & 0xFFFFu;
                const u32 pal = ((entry >> 16) & 0x1Fu) * 32u;
                const std::size_t base = static_cast<std::size_t>(code) * 512u;
                if (base + 512 > tile_sz_) continue;
                for (u32 py = 0; py < 32; ++py) {
                    const u32 dy = ty * 32 + py;
                    if (dy >= kHeight) continue;
                    for (u32 px = 0; px < 16; ++px) {
                        const u8 b = tile_rom_[base + py * 16 + px];
                        const u8 c0 = b & 0x0F;
                        const u8 c1 = b >> 4;
                        const u32 dx = tx * 32 + px * 2;
                        if (c0 && dx < kWidth) out_rgb555[dy * kWidth + dx] = pal_ram[(pal + c0) & 0xFFFu] & 0x7FFFu;
                        if (c1 && dx + 1 < kWidth) out_rgb555[dy * kWidth + dx + 1] = pal_ram[(pal + c1) & 0xFFFu] & 0x7FFFu;
                    }
                }
            }
        }
    }

    // Layer 2: 5bpp Sprites
    if (spr_ram && spr_rom_ && spr_sz_ > 0 && pal_ram) {
        for (int s = 0; s < 512; ++s) {
            const u16* sp = &spr_ram[s * 8];
            const u16 attr = sp[0];
            if ((attr & 0x8000u) == 0) continue;
            const u32 x = sp[1] & 0x1FFu;
            const u32 y = sp[2] & 0x1FFu;
            const u32 code = sp[3];
            const u32 pal = (attr & 0x1Fu) * 32u;
            const std::size_t base = static_cast<std::size_t>(code) * 128u;
            if (base + 128 > spr_sz_) continue;
            for (u32 py = 0; py < 16; ++py) {
                const u32 dy = y + py;
                if (dy >= kHeight) continue;
                for (u32 px = 0; px < 8; ++px) {
                    const u8 b = spr_rom_[base + py * 8 + px];
                    const u8 c0 = b & 0x0F;
                    const u8 c1 = b >> 4;
                    const u32 dx = x + px * 2;
                    if (c0 && dx < kWidth) out_rgb555[dy * kWidth + dx] = pal_ram[(pal + c0) & 0xFFFu] & 0x7FFFu;
                    if (c1 && dx + 1 < kWidth) out_rgb555[dy * kWidth + dx + 1] = pal_ram[(pal + c1) & 0xFFFu] & 0x7FFFu;
                }
            }
        }
    }

    // Layer 3: 8x8 4bpp Text / HUD overlay
    if (tx_vram && tile_rom_ && tile_sz_ > 0 && pal_ram) {
        for (u32 ty = 0; ty < 28; ++ty) {
            for (u32 tx = 0; tx < 56; ++tx) {
                const u32 entry = tx_vram[ty * 64 + tx];
                const u32 code = entry & 0xFFFFu;
                const u32 pal = ((entry >> 16) & 0x1Fu) * 16u;
                const std::size_t base = static_cast<std::size_t>(code) * 32u;
                if (base + 32 > tile_sz_) continue;
                for (u32 py = 0; py < 8; ++py) {
                    for (u32 px = 0; px < 4; ++px) {
                        const u8 b = tile_rom_[base + py * 4 + px];
                        const u8 c0 = b & 0x0F;
                        const u8 c1 = b >> 4;
                        const u32 dy = ty * 8 + py;
                        const u32 dx = tx * 8 + px * 2;
                        if (c0) out_rgb555[dy * kWidth + dx] = pal_ram[(pal + c0) & 0xFFFu] & 0x7FFFu;
                        if (c1) out_rgb555[dy * kWidth + dx + 1] = pal_ram[(pal + c1) & 0xFFFu] & 0x7FFFu;
                    }
                }
            }
        }
    }
}

} // namespace cave
