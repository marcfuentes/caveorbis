#pragma once
#include "../core/common/types.hpp"
#include "../core/common/profiler.hpp"

namespace cave {

struct OsdSettings {
    Orientation orientation = Orientation::TateCW;
    bool integer_scaling = true;
    bool scanlines = true;
    SyncMode sync_mode = SyncMode::ExactArcadeSpeed;
    SlowdownMode slowdown = SlowdownMode::AuthenticHardware;
    bool la4708_filter = true;
    u32 rapid_fire_hz = 15;   // 30, 20, 15, 12, 10 Hz
    u32 frame_delay_ms = 0;   // 0..10 ms
    u32 run_ahead_frames = 0; // 0..2 frames (1st Gen / PGM)
    bool show_hud = false;
    bool input_display = false;
    int active_slot = 0;
};

class OsdManager {
public:
    void draw_char(u16* fb_rgb555, u32 w, u32 h, u32 x, u32 y, char ch, u16 color);
    void draw_text(u16* fb_rgb555, u32 w, u32 h, u32 x, u32 y, const char* text, u16 color);
    void draw_banner(u16* fb_rgb555, u32 w, u32 h, const char* text);
    void draw_hud(u16* fb_rgb555, u32 w, u32 h, const FrameTelemetry& t);
    void draw_input_display(u16* fb_rgb555, u32 w, u32 h, u16 buttons);
};

} // namespace cave
