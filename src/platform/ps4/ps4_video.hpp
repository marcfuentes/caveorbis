#pragma once

#include "../../core/common/types.hpp"

namespace cave {

class Ps4VideoDirect {
public:
    static constexpr u32 kScreenW = 1920;
    static constexpr u32 kScreenH = 1080;
    static constexpr int kNumBuffers = 3;

    bool init();
    void present(const u16* fb_rgb555, u32 src_w, u32 src_h,
                 Orientation orient, bool integer_scale, bool scanlines);
    void shutdown();

private:
    int video_handle_ = -1;
    u64 flip_eq_ = 0;
    u32* buffers_[kNumBuffers]{};
    int current_buf_ = 0;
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
