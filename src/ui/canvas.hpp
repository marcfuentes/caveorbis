// The menus' drawing surface: 640 x 360 (three times that is the console's 1920 x 1080), RGB555 like the games'.
#pragma once

#include "../core/common/types.hpp"

#include <string>
#include <vector>

namespace cave {

constexpr u16 rgb(u32 r, u32 g, u32 b) { return static_cast<u16>(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3)); }

class Canvas {
public:
    static constexpr int kWidth = 640, kHeight = 360;
    static constexpr int kCharW = 8, kCharH = 16;

    Canvas() : px_(static_cast<std::size_t>(kWidth) * kHeight, 0) {}
    Canvas(int w, int h) : w_(w), h_(h), px_(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0) {}

    int width() const { return w_; }
    int height() const { return h_; }
    const u16* pixels() const { return px_.data(); }

    void clear(u16 color) { fill(0, 0, w_, h_, color); }
    void fill(int x, int y, int w, int h, u16 color);
    void frame(int x, int y, int w, int h, u16 color); // a one-pixel border
    void dim();                                        // everything a third as bright
    // UTF-8 text (Latin-1's letters; others show as '?'), top left at (x, y)
    void text(int x, int y, const std::string& s, u16 color, int scale = 1);
    static int text_width(const std::string& s, int scale = 1);
    // `s` cut to `chars` characters, with dots where it was cut
    static std::string fit(const std::string& s, int chars);
    // A controller button's picture; returns its width. `b` is one bit of pad::
    int button(int x, int y, u32 b);
    static std::string button_name(u32 b);
    // A game's picture, turned and fitted inside the given area
    void picture(const u16* src, u32 src_w, u32 src_h, Orientation orient, int x, int y, int w, int h);

private:
    void dot(int x, int y, u16 color) {
        if (x >= 0 && y >= 0 && x < w_ && y < h_) px_[static_cast<std::size_t>(y * w_ + x)] = color;
    }
    int w_ = kWidth, h_ = kHeight;
    std::vector<u16> px_;
};

} // namespace cave
