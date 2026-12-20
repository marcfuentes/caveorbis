#pragma once
#include "../../common/types.hpp"

namespace cave {

// ICS2115 WaveFront 32-channel PCM Wavetable Synthesizer (IGS PGM)
class Ics2115 {
public:
    static constexpr int kVoices = 32;

    void init(const u8* wave_rom, std::size_t rom_size);
    void reset();
    void write_reg(u8 offset, u8 val);
    u8   read_reg(u8 offset) const;
    void generate_samples(s16* out_stereo, std::size_t frames, double sample_rate);

private:
    struct Voice {
        bool active = false;
        u32 addr = 0;
        u32 end_addr = 0;
        u16 freq = 0x400;
        u8  vol = 255;
        u8  pan = 128;
        double phase = 0.0;
    };

    const u8* rom_ = nullptr;
    std::size_t rom_size_ = 0;
    u8 reg_select_ = 0;
    u8 active_osc_ = 0;
    Voice voices_[kVoices]{};
};

} // namespace cave
