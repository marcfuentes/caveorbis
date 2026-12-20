#pragma once
// Video of the CAVE 68000 boards: up to 3 038 tilemap chips (512x512) and the 013 sprite chip.
// Based on MAME's cave_v.cpp, sprite013.cpp and tmap038.cpp (BSD-3-Clause, Luca Elia and others).
#include "../../common/types.hpp"
#include <cstddef>
#include <vector>

namespace cave {

class Cave1Vdp {
public:
    static constexpr u32 kWidth = 320;
    static constexpr u32 kHeight = 240;
    static constexpr int kLayers = 3;

    // How sprite pixels are stored in the ROM (already in the board's byte order)
    enum class SpriteFormat : u8 {
        Nibble4Hi, // 4 bpp, the high nibble is the left pixel (DonPachi, DoDonPachi)
        Nibble4Lo, // 4 bpp, the low nibble is the left pixel (Dangun Feveron)
        Pixel8,    // 8 bpp, interleaved by 32-bit words (ESP Ra.De., Guwange)
    };

    struct Config {
        bool sprite_zoom = false;       // false: non-zooming format (DonPachi, DoDonPachi)
        u32 sprite_granularity = 16;    // 16 or 256 colors per sprite palette
        u32 layer_color_base = 0x400;
        u32 layer_granularity = 16;
        u32 background_pen = 0x7F0;
        u32 palette_mask = 0x7FF;
    };

    // Memory and registers of a 038 chip. tiles16 == null: 8x8-only layer
    struct Layer {
        const u16* tiles8 = nullptr;
        const u16* tiles16 = nullptr;
        const u16* lineram = nullptr;
        const u16* regs = nullptr;
    };

    Cave1Vdp();
    void configure(const Config& c) { cfg_ = c; }
    // They take the ROM (decoded in place so Guwange's ~32 MB of sprites are not duplicated)
    void set_tiles(int layer, std::vector<u8>&& rom, int bpp);
    void set_sprites(std::vector<u8>&& rom, SpriteFormat fmt);

    // The 013 chip builds its buffer at the start of vblank, from the active sprite RAM bank
    void latch_sprites(const u16* sprite_ram, std::size_t sprite_ram_words, const u16* video_regs);
    void render(const Layer (&layers)[kLayers], const u16* video_regs, const u16* palette, u16* out_rgb555);

private:
    void draw_layer(int idx, const Layer& l, const u16* video_regs);
    void sprite_plain(int x, int y, std::size_t code, u16 colpri, bool flipx, bool flipy, int w, int h);
    void sprite_zoomed(int x, int y, std::size_t code, u16 colpri, bool flipx, bool flipy, int w, int h, int zx, int zy);

    Config cfg_{};
    std::vector<u8> tiles_[kLayers];  // 1 byte per pixel
    std::vector<u8> sprites_;         // 1 byte per pixel, power-of-two size
    std::vector<u16> spr_buf_;        // (prioridad << 14) | (color << 8) | pen
    std::vector<u16> pens_;
    std::vector<u8> prio_;
};

} // namespace cave
