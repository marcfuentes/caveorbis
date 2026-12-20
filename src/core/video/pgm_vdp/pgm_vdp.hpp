#pragma once
#include "../../common/types.hpp"

namespace cave {

class PgmVdp {
public:
    static constexpr u32 kWidth = 448;
    static constexpr u32 kHeight = 224;

    void init(const u8* tile_rom, std::size_t tile_sz, const u8* spr_rom, std::size_t spr_sz);
    void render_frame(const u16* pal_ram, const u32* bg_vram, const u32* tx_vram,
                      const u16* spr_ram, u16* out_rgb555);

private:
    const u8* tile_rom_ = nullptr;
    std::size_t tile_sz_ = 0;
    const u8* spr_rom_ = nullptr;
    std::size_t spr_sz_ = 0;
};

} // namespace cave
