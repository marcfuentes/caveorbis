#include "cave1_vdp.hpp"
#include <algorithm>

namespace cave {

namespace {
constexpr int kW = static_cast<int>(Cave1Vdp::kWidth);
constexpr int kH = static_cast<int>(Cave1Vdp::kHeight);
constexpr int kLayerOffsX = 0x13;
constexpr int kLayerOffsY = -0x12;
constexpr u32 kMaxSpriteClocks = 448u * 272u * 2u; // the chip's drawing budget per frame

int sext10(int v) { v &= 0x3FF; return (v & 0x200) ? v - 0x400 : v; }

// Board palette: xGGGGGRRRRRBBBBB -> xRRRRRGGGGGBBBBB
u16 grb_to_rgb(u16 c) {
    return static_cast<u16>(((c & 0x03E0) << 5) | ((c & 0x7C00) >> 5) | (c & 0x001F));
}

std::vector<u8> unpack_nibbles(const std::vector<u8>& rom, bool high_first) {
    std::vector<u8> px(rom.size() * 2);
    for (std::size_t i = 0; i < rom.size(); ++i) {
        const u8 hi = rom[i] >> 4, lo = rom[i] & 0x0F;
        px[i * 2] = high_first ? hi : lo;
        px[i * 2 + 1] = high_first ? lo : hi;
    }
    return px;
}

// 8x8 tile at 8 bpp (64 bytes): each byte pair b0,b1 gives two pixels (MAME's layout_8x8x8)
// (in the same buffer: no copy needed)
void unpack_tiles8(std::vector<u8>& rom) {
    for (std::size_t i = 0; i + 1 < rom.size(); i += 2) {
        const u8 b0 = rom[i], b1 = rom[i + 1];
        rom[i] = static_cast<u8>((b1 & 0xF0) | (b0 >> 4));
        rom[i + 1] = static_cast<u8>(((b1 & 0x0F) << 4) | (b0 & 0x0F));
    }
}

// 8 bpp sprites (layout_sprites_8bpp): 4 pixels for each group of 4 bytes b0..b3
void unpack_sprites8(std::vector<u8>& rom) {
    for (std::size_t i = 0; i + 3 < rom.size(); i += 4) {
        const u8 b0 = rom[i], b1 = rom[i + 1], b2 = rom[i + 2], b3 = rom[i + 3];
        rom[i + 0] = static_cast<u8>(((b1 & 0x0F) << 4) | (b3 & 0x0F));
        rom[i + 1] = static_cast<u8>((b1 & 0xF0) | (b3 >> 4));
        rom[i + 2] = static_cast<u8>(((b0 & 0x0F) << 4) | (b2 & 0x0F));
        rom[i + 3] = static_cast<u8>((b0 & 0xF0) | (b2 >> 4));
    }
}
} // namespace

Cave1Vdp::Cave1Vdp()
    : spr_buf_(kWidth * kHeight, 0), pens_(kWidth * kHeight, 0), prio_(kWidth * kHeight, 0) {}

void Cave1Vdp::set_tiles(int layer, std::vector<u8>&& rom, int bpp) {
    if (bpp == 8) { unpack_tiles8(rom); tiles_[layer] = std::move(rom); }
    else tiles_[layer] = unpack_nibbles(rom, true);
}

void Cave1Vdp::set_sprites(std::vector<u8>&& rom, SpriteFormat fmt) {
    switch (fmt) {
        case SpriteFormat::Nibble4Hi: sprites_ = unpack_nibbles(rom, true); break;
        case SpriteFormat::Nibble4Lo: sprites_ = unpack_nibbles(rom, false); break;
        case SpriteFormat::Pixel8: unpack_sprites8(rom); sprites_ = std::move(rom); break;
    }
    std::size_t n = 1;
    while (n < sprites_.size()) n <<= 1;
    sprites_.resize(n, 0);
}

// ---- Sprites (chip 013) ----

void Cave1Vdp::sprite_plain(int x, int y, std::size_t code, u16 colpri, bool flipx, bool flipy, int w, int h) {
    const std::size_t mask = sprites_.size() - 1;
    code <<= 8;
    for (int py = std::max(0, -y); py < h && y + py < kH; ++py) {
        const std::size_t row = code + static_cast<std::size_t>((flipy ? h - 1 - py : py) * w);
        u16* dst = &spr_buf_[static_cast<std::size_t>((y + py) * kW)];
        for (int px = std::max(0, -x); px < w && x + px < kW; ++px) {
            const u8 pen = sprites_[(row + static_cast<std::size_t>(flipx ? w - 1 - px : px)) & mask];
            if (pen) dst[x + px] = static_cast<u16>(pen | colpri);
        }
    }
}

// The chip's zoom: positions in 256ths of a pixel; each source pixel lands in its place and is never drawn twice
void Cave1Vdp::sprite_zoomed(int x, int y, std::size_t code, u16 colpri, bool flipx, bool flipy, int w, int h,
                             int zx, int zy) {
    const std::size_t mask = sprites_.size() - 1;
    const int clip_r = kW << 8, clip_b = kH << 8;
    int dx0 = x << 8, dy0 = y << 8;
    int sxb = flipx ? w - 1 : 0, sxe = flipx ? -1 : w, sxi = flipx ? -1 : 1;
    int sy = flipy ? h - 1 : 0, sye = flipy ? -1 : h, syi = flipy ? -1 : 1;
    while (dx0 < 0) { sxb += sxi; if (sxb == sxe) return; dx0 += zx; }
    while (dy0 < 0) { sy += syi; if (sy == sye) return; dy0 += zy; }
    if (dx0 >= clip_r || dy0 >= clip_b) return;
    code <<= 8;
    for (int dy = dy0; sy != sye && dy < clip_b; dy += zy, sy += syi) {
        u16* dst = &spr_buf_[static_cast<std::size_t>((dy >> 8) * kW)];
        const std::size_t row = code + static_cast<std::size_t>(sy * w);
        for (int dx = dx0, sx = sxb; sx != sxe && dx < clip_r; dx += zx, sx += sxi) {
            const u8 pen = sprites_[(row + static_cast<std::size_t>(sx)) & mask];
            if (pen) dst[dx >> 8] = static_cast<u16>(pen | colpri);
        }
    }
}

void Cave1Vdp::latch_sprites(const u16* sprite_ram, std::size_t sprite_ram_words, const u16* video_regs) {
    std::fill(spr_buf_.begin(), spr_buf_.end(), u16{0});
    if (sprites_.empty()) return;

    const bool gflipx = video_regs[0] & 0x8000;
    const bool gflipy = video_regs[1] & 0x8000;
    const u32 banks = static_cast<u32>(sprite_ram_words / 0x2000);
    const u32 bank = (video_regs[4] & 3) % std::max<u32>(1, banks);
    const u16* s = sprite_ram + bank * 0x2000u;
    const bool fixed_pos = (video_regs[5] & 0x3000) != 0; // S.9.6 position format instead of a 10-bit integer
    u32 clk = 0;

    for (int n = 0; n < 1024; ++n, s += 8) {
        clk += 32;
        if (clk > kMaxSpriteClocks) break;

        if (!cfg_.sprite_zoom) {
            const u16 attr = s[0];
            const int w = ((s[4] >> 8) & 0x1F) * 16, h = (s[4] & 0x1F) * 16;
            int x = sext10(s[2]), y = sext10(s[3]);
            if (!w || !h || x + w <= 0 || x >= kW || y + h <= 0 || y >= kH) continue;
            clk += static_cast<u32>(w * h);
            if (clk > kMaxSpriteClocks) break;
            bool flipx = attr & 0x08, flipy = attr & 0x04;
            if (gflipx) { x = kW - x - w; flipx = !flipx; }
            if (gflipy) { y = kH - y - h; flipy = !flipy; }
            const std::size_t code = static_cast<std::size_t>(s[1]) + ((attr & 3u) << 16);
            sprite_plain(x, y, code, static_cast<u16>(((attr & 0x30) << 10) | (attr & 0x3F00)), flipx, flipy, w, h);
            continue;
        }

        int x, y;
        if (!fixed_pos) { x = (s[0] & 0x3FF) << 8; y = (s[1] & 0x3FF) << 8; }
        else { x = s[0] << 2; y = s[1] << 2; }
        const u16 attr = s[2];
        const std::size_t code = static_cast<std::size_t>(s[3]) + ((attr & 3u) << 16);
        const int zx = s[4], zy = s[5];
        const int w = ((s[6] >> 8) & 0x1F) * 16, h = (s[6] & 0x1F) * 16;
        if (!w || !h) continue;
        clk += static_cast<u32>(w * h);
        if (clk > kMaxSpriteClocks) break;

        bool flipx = attr & 0x08, flipy = attr & 0x04;
        const int tw_f = w * zx, th_f = h * zy;
        const int tw = tw_f / 0x100, th = th_f / 0x100;
        if (tw <= 1) x -= 0x80;
        if (th <= 1) y -= 0x80;
        if (!fixed_pos) {
            x >>= 8; y >>= 8;
            if (flipx && zx != 0x100) x += w - tw;
            if (flipy && zy != 0x100) y += h - th;
        } else {
            if (flipx && zx != 0x100) x += (w << 8) - tw_f - 0x80;
            if (flipy && zy != 0x100) y += (h << 8) - th_f - 0x80;
            x >>= 8; y >>= 8;
        }
        x = sext10(x); y = sext10(y);
        if (x + tw <= 0 || x >= kW || y + th <= 0 || y >= kH) continue;

        const u16 colpri = static_cast<u16>(((attr & 0x30) << 10) | (attr & 0x3F00));
        if (gflipx) { x = kW - x - tw; flipx = !flipx; }
        if (gflipy) { y = kH - y - th; flipy = !flipy; }
        if (zx == 0x100 && zy == 0x100) sprite_plain(x, y, code, colpri, flipx, flipy, w, h);
        else sprite_zoomed(x, y, code, colpri, flipx, flipy, w, h, zx, zy);
    }
}

// ---- Tilemap layers (038 chip) ----

void Cave1Vdp::draw_layer(int idx, const Layer& l, const u16* video_regs) {
    const std::vector<u8>& gfx = tiles_[idx];
    if (gfx.empty()) return;
    const std::size_t num_tiles = gfx.size() / 64;

    const bool flipx = !(l.regs[0] & 0x8000);
    const bool flipy = !(l.regs[1] & 0x8000);
    const bool rowscroll = l.lineram && (l.regs[0] & 0x4000);
    const bool rowselect = l.lineram && (l.regs[1] & 0x4000);
    const bool big = l.tiles16 && (l.regs[1] & 0x2000);

    const int offx = kLayerOffsX - (idx + 1) - (big ? 0 : 8);
    const int offy = kLayerOffsY;
    const int offrow = flipy ? 1 : -1;
    const int sx = (l.regs[0] & 0x1FF) - video_regs[0] + (flipx ? offx + 2 : -offx);
    const int sy = (l.regs[1] & 0x1FF) - video_regs[1] + (flipy ? offy + 2 : -offy);

    for (int y = 0; y < kH; ++y) {
        const int line = flipy ? kH - 1 - y : y;
        const u32 lr = (static_cast<u32>(sy + offrow + line) & 0x1FF) * 2;
        const u32 ty = static_cast<u32>(rowselect ? l.lineram[lr + 1] : line + sy) & 0x1FF;
        const int scroll = sx + (rowscroll ? l.lineram[lr] : 0);
        const std::size_t base = static_cast<std::size_t>(y * kW);

        u32 cached = ~0u, color = 0;
        u8 pri = 0;
        const u8* row = nullptr;
        for (int x = 0; x < kW; ++x) {
            const u32 tx = static_cast<u32>((flipx ? kW - 1 - x : x) + scroll) & 0x1FF;
            const u32 col = tx >> 3;
            if (col != cached) {
                cached = col;
                u32 hi, code;
                if (big) {
                    const u32 t = ((ty >> 4) * 32 + (tx >> 4)) * 2;
                    hi = l.tiles16[t];
                    code = l.tiles16[t + 1] * 4u + (col & 1) + ((ty >> 3) & 1) * 2;
                } else {
                    const u32 t = ((ty >> 3) * 64 + col) * 2;
                    hi = l.tiles8[t];
                    code = ((hi & 3u) << 16) | l.tiles8[t + 1];
                }
                color = cfg_.layer_color_base + ((hi >> 8) & 0x3F) * cfg_.layer_granularity;
                pri = static_cast<u8>((hi >> 14) + 1);
                row = &gfx[(code % num_tiles) * 64 + (ty & 7) * 8];
            }
            const u8 pen = row[tx & 7];
            const std::size_t p = base + static_cast<std::size_t>(x);
            if (pen && pri >= prio_[p]) {
                pens_[p] = static_cast<u16>(color + pen);
                prio_[p] = pri;
            }
        }
    }
}

void Cave1Vdp::render(const Layer (&layers)[kLayers], const u16* video_regs, const u16* palette, u16* out) {
    std::fill(pens_.begin(), pens_.end(), static_cast<u16>(cfg_.background_pen));
    std::fill(prio_.begin(), prio_.end(), u8{0});

    // Order: tile priority, then the layer's global priority, then layer number.
    // The first is resolved per pixel in draw_layer.
    for (u16 lp = 0; lp < 4; ++lp) {
        for (int i = 0; i < kLayers; ++i) {
            const u16* r = layers[i].regs;
            if (r && !(r[2] & 0x10) && (r[2] & 3) == lp) draw_layer(i, layers[i], video_regs);
        }
    }
    for (std::size_t p = 0; p < pens_.size(); ++p) {
        const u16 s = spr_buf_[p];
        const bool sprite = s && prio_[p] <= (s >> 14); // the sprite goes under tiles of its own priority
        const u32 pen = sprite ? ((s >> 8) & 0x3Fu) * cfg_.sprite_granularity + (s & 0xFFu) : pens_[p];
        out[p] = grb_to_rgb(palette[pen & cfg_.palette_mask]);
    }
}

} // namespace cave
