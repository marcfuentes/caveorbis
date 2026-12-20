#pragma once
#include "../../common/types.hpp"

namespace cave {

// Yamaha YMZ770C-F (AMMS-A @ 16.384 MHz) + optional LA4708 JAMMA low-pass filter
class Ymz770c {
public:
    void init(const u8* sound_rom, std::size_t rom_size);
    void reset();
    void write_reg(u32 offset, u8 val);
    void generate_samples(s16* out_stereo, std::size_t frames, double sample_rate, bool la4708_filter);

private:
    struct Channel {
        bool active = false;
        bool loop = false;
        bool is_amms_frame = false;
        u16 phrase = 0;
        u8 volume = 255;
        u8 pan = 0x08;
        u32 start_addr = 0;
        u32 addr = 0;
        u32 pcm_pos = 0;
        u32 pcm_len = 0;
        double phase = 0.0;
        s16 pcm_buf[1152]{};
        float synth_v[1024]{};
        u32 synth_offset = 0;
    };

    bool decode_amms_frame(Channel& ch);

    const u8* rom_ = nullptr;
    std::size_t rom_size_ = 0;
    u8 cur_reg_ = 0;
    u8 main_vol_ = 255;
    Channel ch_[16]{};
    float lpf_l_ = 0.0f;
    float lpf_r_ = 0.0f;
};

} // namespace cave
