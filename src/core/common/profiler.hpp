#pragma once

#include "types.hpp"
#include <chrono>

namespace cave {

struct FrameTelemetry {
    double fps = 0.0;
    double cpu_ms = 0.0;
    double blitter_ms = 0.0;
    double present_ms = 0.0;
    double audio_fill_pct = 0.0;
    u32 audio_underruns = 0;
    u32 jit_blocks_compiled = 0;
    JitMode jit_mode = JitMode::Interpreter;
    bool aot_active = false;
};

class ScopedTimer {
public:
    explicit ScopedTimer(double& out_ms)
        : out_ms_(out_ms), start_(std::chrono::steady_clock::now()) {}

    ~ScopedTimer() {
        auto end = std::chrono::steady_clock::now();
        out_ms_ = std::chrono::duration<double, std::milli>(end - start_).count();
    }

private:
    double& out_ms_;
    std::chrono::steady_clock::time_point start_;
};

} // namespace cave
