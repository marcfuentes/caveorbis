#pragma once

#include "../core/common/types.hpp"
#include <string>
#include <vector>

namespace cave {

enum class HitboxKind : u8 {
    Player = 0,
    Bullet = 1,
    Boss   = 2
};

struct HitboxRect {
    s32 x = 0;
    s32 y = 0;
    s32 w = 0;
    s32 h = 0;
    HitboxKind kind = HitboxKind::Player;
};

struct GameHitboxTable {
    const char* set_name = nullptr;
    u32 player_x_ofs = 0;
    u32 player_y_ofs = 0;
    s32 player_half_w = 2;
    s32 player_half_h = 2;
    u32 bullet_base_ofs = 0;
    u32 bullet_stride = 0;
    u32 bullet_count = 0;
    u32 boss_x_ofs = 0;
    u32 boss_y_ofs = 0;
    s32 boss_half_w = 16;
    s32 boss_half_h = 16;
};

class HitboxOverlay {
public:
    static const GameHitboxTable* find_table(const std::string& set_name);

    static void extract_from_ram(const GameHitboxTable& tbl, const u8* ram, std::size_t ram_size,
                                 std::vector<HitboxRect>& out_rects);

    static void draw_rgb555(u16* fb, u32 width, u32 height, const std::vector<HitboxRect>& rects);
};

} // namespace cave
