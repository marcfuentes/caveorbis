// Where each pixel of the console's 1920 x 1080 screen comes from. Kept apart from the console's video output so that it
// can be tried on a computer.
#pragma once

#include "../core/common/types.hpp"

#include <algorithm>

namespace cave {

constexpr u32 kTvWidth = 1920, kTvHeight = 1080;

struct Placement {
    u32 x = 0, y = 0, w = 0, h = 0;
    bool operator==(const Placement& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};

// The rectangle a picture of out_w x out_h (already turned) takes: the largest whole number of times its size that fits,
// or, filling, the screen's whole height (or width)
inline Placement place(u32 out_w, u32 out_h, bool fill) {
    Placement p;
    if (fill) {
        p.h = kTvHeight;
        p.w = out_w * kTvHeight / out_h;
        if (p.w > kTvWidth) { p.w = kTvWidth; p.h = out_h * kTvWidth / out_w; }
    } else {
        const u32 scale = std::max(1u, std::min(kTvWidth / out_w, kTvHeight / out_h));
        p.w = std::min(out_w * scale, kTvWidth);
        p.h = std::min(out_h * scale, kTvHeight);
    }
    p.x = (kTvWidth - p.w) / 2;
    p.y = (kTvHeight - p.h) / 2;
    return p;
}

// Calls row(y, x, pixels, width) for every row of the picture on screen, as XRGB8888. The source may not be wider or
// taller than 1920
template <typename Row>
Placement compose(const u16* src, u32 src_w, u32 src_h, Orientation orient, bool fill, bool scanlines, Row&& row) {
    const bool turned = orient == Orientation::TateCW || orient == Orientation::TateCCW;
    const u32 ow = turned ? src_h : src_w, oh = turned ? src_w : src_h;
    const Placement p = place(ow, oh, fill);

    // Source index = what the row adds (by v, the row in the turned picture) + what the column adds (by u)
    u32 column[kTvWidth];
    for (u32 i = 0; i < p.w; ++i) {
        const u32 u = i * ow / p.w;
        column[i] = orient == Orientation::Yoko ? u
                    : orient == Orientation::TateCW ? (src_h - 1 - u) * src_w
                    : orient == Orientation::TateCCW ? u * src_w
                    : src_w - 1 - u;
    }
    const auto row_base = [&](u32 v) {
        return orient == Orientation::Yoko ? v * src_w
               : orient == Orientation::TateCW ? v
               : orient == Orientation::TateCCW ? src_w - 1 - v
               : (src_h - 1 - v) * src_w;
    };
    alignas(16) u32 line[kTvWidth];
    alignas(16) u32 dark[kTvWidth];
    u32 built = ~0u;
    for (u32 j = 0; j < p.h; ++j) {
        const u32 v = j * oh / p.h;
        if (v != built) {
            built = v;
            const u16* from = src + row_base(v);
            for (u32 i = 0; i < p.w; ++i) {
                line[i] = rgb555_to_xrgb8888(from[column[i]]);
                dark[i] = ((line[i] >> 1) & 0x007F7F7Fu) | 0xFF000000u;
            }
        }
        // (a scanline: the last of the rows a source row covers, where it covers two or more)
        const bool last = scanlines && p.h >= oh * 2 && (j + 1 == p.h || (j + 1) * oh / p.h != v);
        row(p.y + j, p.x, last ? dark : line, p.w);
    }
    return p;
}

} // namespace cave
