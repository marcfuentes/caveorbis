#pragma once
// Yamaha YMZ280B: 8 voices (4-bit ADPCM, 8- and 16-bit PCM) at clock/384 = 44.1 kHz.
// Based on MAME's src/devices/sound/ymz280b.cpp (BSD-3-Clause, Aaron Giles and others).
#include "../../common/types.hpp"
#include <cstddef>

namespace cave {

class Ymz280b {
public:
    static constexpr int kNumVoices = 8;
    // The voices advance at twice the chip's 44.1 kHz output rate (MAME: INTERNAL_SAMPLE_RATE = master_clock * 2, with
    // output_step = fnum + 1 at 9 fractional bits). Calling next_sample() at 44.1 kHz plays everything an octave low.
    static constexpr double kNativeRate = 88200.0; // 2 x 16.9344 MHz / 384

    // All state lives here (serializable with memcpy)
    struct Voice {
        u8 playing = 0, keyon = 0, looping = 0, mode = 0;
        bool ended = false;
        u16 fnum = 0;
        u8 level = 0, pan = 8;
        u32 start = 0, stop = 0, loop_start = 0, loop_end = 0; // in nibbles (byte address * 2)
        u32 position = 0, loop_count = 0;
        s32 signal = 0, step = 0x7F, loop_signal = 0, loop_step = 0x7F;
        s32 output_left = 0, output_right = 0, output_step = 1, output_pos = 512;
        s32 last_sample = 0, curr_sample = 0;
    };
    struct State {
        Voice voice[kNumVoices]{};
        u8 current_reg = 0, status = 0, irq_mask = 0, irq_enable = 0, keyon_enable = 0, ext_mem_enable = 0;
        u8 ext_readlatch = 0;
        u32 ext_addr = 0, ext_addr_hi = 0, ext_addr_mid = 0;
    };

    void init(const u8* rom, std::size_t size);
    void reset();
    // even offset: register select / external memory; odd offset: data / status
    void write(u32 offset, u8 value);
    u8 read(u32 offset);
    bool irq() const { return st_.irq_enable && (st_.status & st_.irq_mask); }
    // One 44.1 kHz step; returns the mix at 16-bit scale (L and R separately)
    void next_sample(s32& left, s32& right);

    State& state() { return st_; }
    const State& state() const { return st_; }

private:
    u8 rom_byte(u32 addr) const { return (rom_ && addr < size_) ? rom_[addr] : 0; }
    void write_register(u8 data);
    void update_step(Voice& v);
    void update_volumes(Voice& v);
    s32 decode(Voice& v, int index);
    void end_voice(Voice& v, int index);

    const u8* rom_ = nullptr;
    std::size_t size_ = 0;
    State st_{};
};

} // namespace cave
