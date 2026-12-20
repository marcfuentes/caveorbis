#pragma once

#include "../common/types.hpp"
#include <algorithm>
#include <cmath>

namespace cave {

// Dynamic Rate Control (DRC) linear/Hermite resampler -> 48 kHz stereo
class DrcResampler {
public:
    void configure(double source_hz, double target_hz, SyncMode sync_mode, double native_refresh_hz) {
        double base_ratio = source_hz / target_hz;
        if (sync_mode == SyncMode::VSyncLock60Hz && native_refresh_hz > 0.0) {
            base_ratio *= (native_refresh_hz / 60.0);
        }
        base_ratio_ = base_ratio;
        current_ratio_ = base_ratio;
        frac_pos_ = 0.0;
        prev_l_ = 0;
        prev_r_ = 0;
    }

    // buffer_fill_ratio in [0.0, 1.0], target = 0.5
    void update_drc(double buffer_fill_ratio) {
        constexpr double kMaxSkew = 0.005; // +/- 0.5%
        const double err = 0.5 - buffer_fill_ratio;
        const double adj = std::clamp(err * 0.01, -kMaxSkew, kMaxSkew);
        current_ratio_ = base_ratio_ * (1.0 - adj);
    }

    std::size_t process(const s16* in_stereo, std::size_t in_frames,
                        s16* out_stereo, std::size_t max_out_frames) {
        if (in_frames == 0 || max_out_frames == 0) return 0;
        std::size_t out_count = 0;
        while (out_count < max_out_frames) {
            const std::size_t idx = static_cast<std::size_t>(frac_pos_);
            if (idx + 1 >= in_frames) break;

            const double t = frac_pos_ - static_cast<double>(idx);
            const s16 l0 = in_stereo[idx * 2 + 0];
            const s16 r0 = in_stereo[idx * 2 + 1];
            const s16 l1 = in_stereo[(idx + 1) * 2 + 0];
            const s16 r1 = in_stereo[(idx + 1) * 2 + 1];

            out_stereo[out_count * 2 + 0] = static_cast<s16>(l0 + (l1 - l0) * t);
            out_stereo[out_count * 2 + 1] = static_cast<s16>(r0 + (r1 - r0) * t);
            out_count++;
            frac_pos_ += current_ratio_;
        }
        frac_pos_ -= static_cast<double>(in_frames - 1);
        if (frac_pos_ < 0.0) frac_pos_ = 0.0;
        prev_l_ = in_stereo[(in_frames - 1) * 2 + 0];
        prev_r_ = in_stereo[(in_frames - 1) * 2 + 1];
        return out_count;
    }

    double current_ratio() const { return current_ratio_; }

private:
    double base_ratio_ = 1.0;
    double current_ratio_ = 1.0;
    double frac_pos_ = 0.0;
    s16 prev_l_ = 0;
    s16 prev_r_ = 0;
};

} // namespace cave
