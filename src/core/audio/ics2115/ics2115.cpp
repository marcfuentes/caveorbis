#include "ics2115.hpp"
#include <algorithm>
#include <cstring>

namespace cave {

void Ics2115::init(const u8* wave_rom, std::size_t rom_size) {
    rom_ = wave_rom;
    rom_size_ = rom_size;
    reset();
}

void Ics2115::reset() {
    std::memset(voices_, 0, sizeof(voices_));
    reg_select_ = 0;
    active_osc_ = 0;
}

void Ics2115::write_reg(u8 offset, u8 val) {
    if (offset == 1) {
        reg_select_ = val;
    } else if (offset == 2 || offset == 3) {
        if (reg_select_ == 0x4F) {
            active_osc_ = val & 31;
        } else if (reg_select_ == 0x00) {
            voices_[active_osc_].active = (val & 0x80) != 0;
        } else if (reg_select_ == 0x01) {
            voices_[active_osc_].freq = static_cast<u16>(val) << 4;
        } else if (reg_select_ == 0x08) {
            voices_[active_osc_].vol = val;
        } else if (reg_select_ == 0x09) {
            voices_[active_osc_].pan = val;
        }
    }
}

u8 Ics2115::read_reg(u8 offset) const {
    (void)offset;
    return 0;
}

void Ics2115::generate_samples(s16* out_stereo, std::size_t frames, double sample_rate) {
    if (!out_stereo || frames == 0) return;
    std::memset(out_stereo, 0, frames * 2 * sizeof(s16));
    if (!rom_ || rom_size_ == 0) return;

    const double base_step = 33075.0 / sample_rate;
    for (std::size_t i = 0; i < frames; ++i) {
        s32 mix_l = 0;
        s32 mix_r = 0;
        for (int v = 0; v < kVoices; ++v) {
            auto& ch = voices_[v];
            if (!ch.active) continue;
            const std::size_t idx = ch.addr + static_cast<std::size_t>(ch.phase);
            if (idx >= rom_size_) {
                ch.active = false;
                continue;
            }
            const s32 s = (static_cast<s8>(rom_[idx]) * 128 * ch.vol) >> 8;
            mix_l += (s * (255 - ch.pan)) >> 8;
            mix_r += (s * ch.pan) >> 8;
            ch.phase += base_step * (static_cast<double>(ch.freq) / 1024.0);
        }
        out_stereo[i * 2 + 0] = static_cast<s16>(std::clamp(mix_l, -32768, 32767));
        out_stereo[i * 2 + 1] = static_cast<s16>(std::clamp(mix_r, -32768, 32767));
    }
}

} // namespace cave
