#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>

namespace cave {

using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using s8  = std::int8_t;
using s16 = std::int16_t;
using s32 = std::int32_t;
using s64 = std::int64_t;

enum class HardwareBoard : u8 {
    Cave1stGen = 0,
    CaveCV1000 = 1,
    IgsPgm     = 2
};

enum class Orientation : u8 {
    Yoko    = 0, // 0 deg
    TateCW  = 1, // 90 deg CW
    TateCCW = 2, // 270 deg CCW
    Yoko180 = 3  // upside down
};

enum class SyncMode : u8 {
    ExactArcadeSpeed = 0,
    VSyncLock60Hz    = 1
};

enum class SlowdownMode : u8 {
    AuthenticHardware = 0,
    Reduced           = 1,
    None              = 2
};

enum class JitMode : u8 {
    Interpreter = 0,
    DualMapWX   = 1,
    DirectRWX   = 2
};

// Convert RGB555 (0rrrrrgggggbbbbb) to XRGB8888 (0xFFRRGGBB)
inline constexpr u32 rgb555_to_xrgb8888(u16 c) {
    u32 r = (c >> 10) & 0x1F;
    u32 g = (c >> 5)  & 0x1F;
    u32 b = c & 0x1F;
    r = (r << 3) | (r >> 2);
    g = (g << 3) | (g >> 2);
    b = (b << 3) | (b >> 2);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

} // namespace cave
