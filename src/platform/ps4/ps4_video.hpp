#pragma once

#include "../../core/common/types.hpp"
#include "../../ui/canvas.hpp"
#include "../../ui/compose.hpp"

namespace cave {

class Ps4VideoDirect {
public:
    static constexpr u32 kScreenW = kTvWidth;
    static constexpr u32 kScreenH = kTvHeight;
    static constexpr int kNumBuffers = 3;

    bool init();
    // Puts a picture on the screen (see compose()), and over it, at twice its size in the top left corner (beside the
    // picture of a vertical game), `overlay` if given
    void present(const u16* fb_rgb555, u32 src_w, u32 src_h, Orientation orient, bool fill, bool scanlines,
                 const Canvas* overlay = nullptr);
    void shutdown();

private:
    int video_handle_ = -1;
    u64 flip_eq_ = 0;
    u32* buffers_[kNumBuffers]{};
    Placement placed_[kNumBuffers]{}; // where each buffer's picture is: elsewhere it is black
    bool overlaid_[kNumBuffers]{};    // but for an overlay's corner
    int current_buf_ = 0;
    static constexpr u32 kOverlayAt = 24; // the overlay's distance from the top left corner
    u32 overlay_width_ = 0, overlay_height_ = 0;
    s64 flip_arg_ = 1;
};

class Ps4VideoPiglet {
public:
    bool try_init();
    bool is_available() const { return available_; }
    void present(const u16* fb_rgb555, u32 src_w, u32 src_h,
                 Orientation orient, bool integer_scale, bool scanlines);
    void shutdown();

private:
    bool available_ = false;
};

} // namespace cave
