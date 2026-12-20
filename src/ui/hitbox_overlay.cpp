#include "hitbox_overlay.hpp"
#include "../core/common/endian.hpp"
#include <algorithm>

namespace cave {

namespace {

constexpr GameHitboxTable kHitboxTables[] = {
    // CAVE CV1000
    { "mushisam", 0x001000, 0x001002, 2, 2, 0x020000, 32, 256, 0x002000, 0x002002, 16, 16 },
    { "futari15", 0x001000, 0x001002, 2, 2, 0x020000, 32, 256, 0x002000, 0x002002, 16, 16 },
    { "espgal2",  0x001000, 0x001002, 2, 2, 0x020000, 32, 256, 0x002000, 0x002002, 16, 16 },
    { "deathsml", 0x001000, 0x001002, 2, 2, 0x020000, 32, 256, 0x002000, 0x002002, 16, 16 },
    // CAVE 1st Gen / IGS PGM
    { "ddonpach", 0x000400, 0x000402, 2, 2, 0x004000, 16, 128, 0x000800, 0x000802, 14, 14 },
    { "esprade",  0x000400, 0x000402, 2, 2, 0x004000, 16, 128, 0x000800, 0x000802, 14, 14 },
    { "ddp3",     0x000800, 0x000802, 2, 2, 0x008000, 24, 256, 0x001000, 0x001002, 16, 16 },
    { "ket",      0x000800, 0x000802, 2, 2, 0x008000, 24, 256, 0x001000, 0x001002, 16, 16 },
};

inline u16 color_for_kind(HitboxKind kind) {
    switch (kind) {
        case HitboxKind::Player: return 0x03E0u; // Bright green
        case HitboxKind::Bullet: return 0x7C00u; // Bright red
        case HitboxKind::Boss:   return 0x7FE0u; // Yellow
    }
    return 0x7FFFu;
}

} // namespace

const GameHitboxTable* HitboxOverlay::find_table(const std::string& set_name) {
    for (const auto& t : kHitboxTables) {
        if (set_name == t.set_name) return &t;
    }
    return nullptr;
}

void HitboxOverlay::extract_from_ram(const GameHitboxTable& tbl, const u8* ram, std::size_t ram_size,
                                     std::vector<HitboxRect>& out_rects) {
    out_rects.clear();
    if (!ram || ram_size < 4) return;

    auto read_s16_be = [&](u32 ofs, s32& out) -> bool {
        if (static_cast<std::size_t>(ofs) + 1 >= ram_size) return false;
        out = static_cast<s16>(read_be16(ram + ofs));
        return true;
    };

    s32 px = 0, py = 0;
    if (read_s16_be(tbl.player_x_ofs, px) && read_s16_be(tbl.player_y_ofs, py) && (px != 0 || py != 0)) {
        out_rects.push_back({ px - tbl.player_half_w, py - tbl.player_half_h,
                              tbl.player_half_w * 2 + 1, tbl.player_half_h * 2 + 1,
                              HitboxKind::Player });
    }

    for (u32 i = 0; i < tbl.bullet_count; ++i) {
        const u32 base = tbl.bullet_base_ofs + i * tbl.bullet_stride;
        if (static_cast<std::size_t>(base) + 5 >= ram_size) break;
        const u16 active = read_be16(ram + base);
        if (active == 0) continue;
        s32 bx = 0, by = 0;
        if (read_s16_be(base + 2, bx) && read_s16_be(base + 4, by)) {
            out_rects.push_back({ bx - 2, by - 2, 5, 5, HitboxKind::Bullet });
        }
    }

    s32 ex = 0, ey = 0;
    if (read_s16_be(tbl.boss_x_ofs, ex) && read_s16_be(tbl.boss_y_ofs, ey) && (ex != 0 || ey != 0)) {
        out_rects.push_back({ ex - tbl.boss_half_w, ey - tbl.boss_half_h,
                              tbl.boss_half_w * 2 + 1, tbl.boss_half_h * 2 + 1,
                              HitboxKind::Boss });
    }
}

void HitboxOverlay::draw_rgb555(u16* fb, u32 width, u32 height, const std::vector<HitboxRect>& rects) {
    if (!fb || width == 0 || height == 0) return;
    for (const auto& r : rects) {
        if (r.w <= 0 || r.h <= 0) continue;
        const s32 x0 = std::max<s32>(0, r.x);
        const s32 y0 = std::max<s32>(0, r.y);
        const s32 x1 = std::min<s32>(static_cast<s32>(width) - 1, r.x + r.w - 1);
        const s32 y1 = std::min<s32>(static_cast<s32>(height) - 1, r.y + r.h - 1);
        if (x0 > x1 || y0 > y1) continue;

        const u16 col = color_for_kind(r.kind);
        for (s32 x = x0; x <= x1; ++x) {
            fb[y0 * width + x] = col;
            fb[y1 * width + x] = col;
        }
        for (s32 y = y0; y <= y1; ++y) {
            fb[y * width + x0] = col;
            fb[y * width + x1] = col;
        }
    }
}

} // namespace cave
