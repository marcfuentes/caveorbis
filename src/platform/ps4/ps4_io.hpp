#pragma once
#include "../../core/common/types.hpp"
#include "../platform_interface.hpp"
#include "../../ui/controls.hpp"
#include <cstddef>

namespace cave {

class Ps4Audio {
public:
    static constexpr u32 kSampleRate = 48000;
    static constexpr u32 kGrainSize = 256;

    bool init();
    void submit(const s16* stereo_pcm);
    void generate_test_tone_440hz(s16* out_stereo, std::size_t frames, double& phase);
    u32  underruns() const { return underruns_; }
    void shutdown();

private:
    int handle_ = -1;
    u32 underruns_ = 0;
};

class Ps4Input {
public:
    bool init();
    PadState poll();

private:
    int pad_handle_ = -1;
};

} // namespace cave
