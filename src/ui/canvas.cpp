#include "canvas.hpp"

#include "controls.hpp"
#include "font8x16.hpp"

#include <algorithm>

namespace cave {

namespace {
// The next character of a UTF-8 string, as a Latin-1 code
int next_char(const std::string& s, std::size_t& at) {
    const auto c = static_cast<unsigned char>(s[at++]);
    if (c < 0x80) return c;
    int code = 0, more = 0;
    if ((c & 0xE0) == 0xC0) { code = c & 0x1F; more = 1; }
    else if ((c & 0xF0) == 0xE0) { code = c & 0x0F; more = 2; }
    else if ((c & 0xF8) == 0xF0) { code = c & 0x07; more = 3; }
    for (; more > 0 && at < s.size(); --more) code = (code << 6) | (static_cast<unsigned char>(s[at++]) & 0x3F);
    return code < 256 ? code : '?';
}

int glyph_of(int code) {
    if (code >= 32 && code <= 126) return code - 32;
    if (code >= 160 && code <= 255) return code - 160 + 95;
    return '?' - 32;
}

int length(const std::string& s) {
    int n = 0;
    for (std::size_t at = 0; at < s.size(); ++n) next_char(s, at);
    return n;
}
} // namespace

void Canvas::fill(int x, int y, int w, int h, u16 color) {
    const int x0 = std::max(x, 0), y0 = std::max(y, 0), x1 = std::min(x + w, w_), y1 = std::min(y + h, h_);
    for (int j = y0; j < y1; ++j) {
        std::fill(px_.begin() + (j * w_ + x0), px_.begin() + (j * w_ + std::max(x0, x1)), color);
    }
}

void Canvas::frame(int x, int y, int w, int h, u16 color) {
    fill(x, y, w, 1, color);
    fill(x, y + h - 1, w, 1, color);
    fill(x, y, 1, h, color);
    fill(x + w - 1, y, 1, h, color);
}

void Canvas::dim() {
    for (u16& p : px_) {
        const u32 r = ((p >> 10) & 0x1F) / 3, g = ((p >> 5) & 0x1F) / 3, b = (p & 0x1F) / 3;
        p = static_cast<u16>((r << 10) | (g << 5) | b);
    }
}

void Canvas::text(int x, int y, const std::string& s, u16 color, int scale) {
    for (std::size_t at = 0; at < s.size(); x += kCharW * scale) {
        const std::uint8_t* rows = font::kGlyphs[glyph_of(next_char(s, at))];
        for (int j = 0; j < kCharH; ++j) {
            for (int i = 0; i < kCharW; ++i) {
                if (rows[j] & (0x80 >> i)) fill(x + i * scale, y + j * scale, scale, scale, color);
            }
        }
    }
}

int Canvas::text_width(const std::string& s, int scale) { return length(s) * kCharW * scale; }

std::string Canvas::fit(const std::string& s, int chars) {
    if (length(s) <= chars) return s;
    std::size_t at = 0;
    for (int n = 0; n < chars - 3 && at < s.size(); ++n) next_char(s, at);
    return s.substr(0, at) + "...";
}

std::string Canvas::button_name(u32 b) {
    switch (b) {
        case pad::Cross: return "X";
        case pad::Circle: return "O";
        case pad::Square: return "\u25A1"; // (these two are only drawn, by button())
        case pad::Triangle: return "\u25B3";
        case pad::L1: return "L1";
        case pad::R1: return "R1";
        case pad::L2: return "L2";
        case pad::R2: return "R2";
        case pad::L3: return "L3";
        case pad::R3: return "R3";
        case pad::Options: return "OPTIONS";
        case pad::Touch: return "TOUCH PAD";
        default: return "-";
    }
}

int Canvas::button(int x, int y, u32 b) {
    if (b == pad::Cross || b == pad::Circle || b == pad::Square || b == pad::Triangle) {
        fill(x, y, 16, 16, rgb(40, 44, 60));
        const u16 c = b == pad::Cross ? rgb(124, 178, 232) : b == pad::Circle ? rgb(255, 102, 102)
                      : b == pad::Square ? rgb(255, 130, 200) : rgb(80, 224, 170);
        for (int i = 0; i <= 8; ++i) {
            if (b == pad::Cross) {
                for (int t = 0; t < 2; ++t) { dot(x + 3 + i + t, y + 3 + i, c); dot(x + 11 - i + t, y + 3 + i, c); }
            } else if (b == pad::Square) {
                for (int t = 0; t < 2; ++t) {
                    dot(x + 3 + i, y + 3 + t, c); dot(x + 3 + i, y + 11 + t, c);
                    dot(x + 3 + t, y + 3 + i, c); dot(x + 11 + t, y + 3 + i, c);
                }
            } else if (b == pad::Triangle) {
                for (int t = 0; t < 2; ++t) { dot(x + 8 - i / 2 - t, y + 3 + i, c); dot(x + 8 + i / 2 + t, y + 3 + i, c); }
                dot(x + 4 + i, y + 11, c); dot(x + 4 + i, y + 12, c);
            }
        }
        if (b == pad::Circle) {
            for (int j = 0; j < 16; ++j) {
                for (int i = 0; i < 16; ++i) {
                    const int d = (2 * i - 15) * (2 * i - 15) + (2 * j - 15) * (2 * j - 15);
                    if (d >= 7 * 7 && d <= 11 * 11) dot(x + i, y + j, c);
                }
            }
        }
        return 16;
    }
    const std::string name = button_name(b);
    const int w = text_width(name) + 8;
    fill(x, y, w, 16, rgb(40, 44, 60));
    text(x + 4, y, name, rgb(232, 232, 240));
    return w;
}

void Canvas::picture(const u16* src, u32 src_w, u32 src_h, Orientation orient, int x, int y, int w, int h) {
    if (!src || !src_w || !src_h || w <= 0 || h <= 0) return;
    const bool turned = orient == Orientation::TateCW || orient == Orientation::TateCCW;
    const int ow = static_cast<int>(turned ? src_h : src_w), oh = static_cast<int>(turned ? src_w : src_h);
    int dw = w, dh = oh * w / ow;
    if (dh > h) { dh = h; dw = ow * h / oh; }
    for (int j = 0; j < dh; ++j) {
        const u32 v = static_cast<u32>(j * oh / dh);
        for (int i = 0; i < dw; ++i) {
            const u32 u = static_cast<u32>(i * ow / dw);
            u32 sx = u, sy = v;
            if (orient == Orientation::TateCW) { sx = v; sy = src_h - 1 - u; }
            else if (orient == Orientation::TateCCW) { sx = src_w - 1 - v; sy = u; }
            else if (orient == Orientation::Yoko180) { sx = src_w - 1 - u; sy = src_h - 1 - v; }
            dot(x + (w - dw) / 2 + i, y + (h - dh) / 2 + j, src[sy * src_w + sx]);
        }
    }
}

} // namespace cave
