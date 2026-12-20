#include "ymz280b.hpp"
#include <algorithm>

namespace cave {

namespace {
constexpr int kFracBits = 9;
constexpr s32 kFracOne = 1 << kFracBits;
constexpr int kIndexScale[8] = {0x0E6, 0x0E6, 0x0E6, 0x0E6, 0x133, 0x199, 0x200, 0x266};
constexpr s32 diff_lookup(int nib) {
    const s32 value = (nib & 7) * 2 + 1;
    return (nib & 8) ? -value : value;
}
} // namespace

void Ymz280b::init(const u8* rom, std::size_t size) {
    rom_ = rom;
    size_ = size;
    reset();
}

void Ymz280b::reset() {
    st_ = State{};
    for (Voice& v : st_.voice) {
        update_step(v);
        update_volumes(v);
    }
}

void Ymz280b::update_step(Voice& v) {
    const u32 freq = (v.mode == 1) ? (v.fnum & 0xFF) : (v.fnum & 0x1FF);
    v.output_step = static_cast<s32>(freq + 1);
}

void Ymz280b::update_volumes(Voice& v) {
    if (v.pan == 8) {
        v.output_left = v.output_right = v.level;
    } else if (v.pan < 8) {
        v.output_left = v.level;
        v.output_right = (v.pan == 0) ? 0 : v.level * (v.pan - 1) / 7;
    } else {
        v.output_left = v.level * (15 - v.pan) / 7;
        v.output_right = v.level;
    }
}

void Ymz280b::write(u32 offset, u8 value) {
    if ((offset & 1) == 0) st_.current_reg = value;
    else write_register(value);
}

u8 Ymz280b::read(u32 offset) {
    if ((offset & 1) == 0) {
        if (!st_.ext_mem_enable) return 0xFF;
        const u8 ret = st_.ext_readlatch;
        st_.ext_readlatch = rom_byte(st_.ext_addr);
        st_.ext_addr = (st_.ext_addr + 1) & 0xFFFFFF;
        return ret;
    }
    // Reading the status clears it and lowers the IRQ
    const u8 result = st_.status;
    st_.status = 0;
    return result;
}

void Ymz280b::write_register(u8 data) {
    const u8 reg = st_.current_reg;
    if (reg < 0x80) {
        Voice& v = st_.voice[(reg >> 2) & 7];
        switch (reg & 0xE3) {
            case 0x00:
                v.fnum = static_cast<u16>((v.fnum & 0x100) | data);
                update_step(v);
                break;
            case 0x01: {
                v.fnum = static_cast<u16>((v.fnum & 0xFF) | ((data & 1) << 8));
                v.looping = (data & 0x10) >> 4;
                if ((data & 0x60) == 0) data &= 0x7F; // no mode: same as key-off
                else v.mode = (data & 0x60) >> 5;
                if (!v.keyon && (data & 0x80) && st_.keyon_enable) {
                    v.playing = 1;
                    v.position = v.start;
                    v.signal = v.loop_signal = 0;
                    v.step = v.loop_step = 0x7F;
                    v.loop_count = 0;
                } else if (v.keyon && !(data & 0x80)) {
                    v.playing = 0;
                }
                v.keyon = (data & 0x80) >> 7;
                update_step(v);
                break;
            }
            case 0x02: v.level = data; update_volumes(v); break;
            case 0x03: v.pan = data & 0x0F; update_volumes(v); break;
            case 0x20: v.start = (v.start & (0x00FFFFu << 1)) | (static_cast<u32>(data) << 17); break;
            case 0x21: v.loop_start = (v.loop_start & (0x00FFFFu << 1)) | (static_cast<u32>(data) << 17); break;
            case 0x22: v.loop_end = (v.loop_end & (0x00FFFFu << 1)) | (static_cast<u32>(data) << 17); break;
            case 0x23: v.stop = (v.stop & (0x00FFFFu << 1)) | (static_cast<u32>(data) << 17); break;
            case 0x40: v.start = (v.start & (0xFF00FFu << 1)) | (static_cast<u32>(data) << 9); break;
            case 0x41: v.loop_start = (v.loop_start & (0xFF00FFu << 1)) | (static_cast<u32>(data) << 9); break;
            case 0x42: v.loop_end = (v.loop_end & (0xFF00FFu << 1)) | (static_cast<u32>(data) << 9); break;
            case 0x43: v.stop = (v.stop & (0xFF00FFu << 1)) | (static_cast<u32>(data) << 9); break;
            case 0x60: v.start = (v.start & (0xFFFF00u << 1)) | (static_cast<u32>(data) << 1); break;
            case 0x61: v.loop_start = (v.loop_start & (0xFFFF00u << 1)) | (static_cast<u32>(data) << 1); break;
            case 0x62: v.loop_end = (v.loop_end & (0xFFFF00u << 1)) | (static_cast<u32>(data) << 1); break;
            case 0x63: v.stop = (v.stop & (0xFFFF00u << 1)) | (static_cast<u32>(data) << 1); break;
            default: break;
        }
        return;
    }
    switch (reg) {
        case 0x84: st_.ext_addr_hi = static_cast<u32>(data) << 16; break;
        case 0x85: st_.ext_addr_mid = static_cast<u32>(data) << 8; break;
        case 0x86:
            st_.ext_addr = st_.ext_addr_hi | st_.ext_addr_mid | data;
            if (st_.ext_mem_enable) st_.ext_readlatch = rom_byte(st_.ext_addr);
            break;
        case 0x87: // external RAM write: these boards have no RAM
            if (st_.ext_mem_enable) st_.ext_addr = (st_.ext_addr + 1) & 0xFFFFFF;
            break;
        case 0xFE: st_.irq_mask = data; break;
        case 0xFF:
            st_.ext_mem_enable = (data & 0x40) >> 6;
            st_.irq_enable = (data & 0x10) >> 4;
            if (st_.keyon_enable && !(data & 0x80)) {
                for (Voice& v : st_.voice) v.playing = 0;
            } else if (!st_.keyon_enable && (data & 0x80)) {
                for (Voice& v : st_.voice) if (v.keyon && v.looping) v.playing = 1;
            }
            st_.keyon_enable = (data & 0x80) >> 7;
            break;
        default: break; // DSP (80h-82h): not implemented, as in MAME
    }
}

void Ymz280b::end_voice(Voice& v, int index) {
    v.ended = true;
    v.playing = 0;
    st_.status |= static_cast<u8>(1u << index);
}

// Decodes the next native sample of a playing voice
s32 Ymz280b::decode(Voice& v, int index) {
    s32 out = 0;
    if (v.mode == 1) { // 4-bit ADPCM
        const u32 val = rom_byte(v.position / 2) >> ((~v.position & 1) << 2);
        v.signal = std::clamp(v.signal + (v.step * diff_lookup(val & 15)) / 8, -32768, 32767);
        v.step = std::clamp((v.step * kIndexScale[val & 7]) >> 8, 0x7F, 0x6000);
        out = v.signal;
        v.position++;
        if (v.looping) {
            if (v.position == v.loop_start && v.loop_count == 0) {
                v.loop_signal = v.signal;
                v.loop_step = v.step;
            }
            if (v.position >= v.loop_end && v.keyon) {
                v.position = v.loop_start;
                v.signal = v.loop_signal;
                v.step = v.loop_step;
                v.loop_count++;
            }
        }
    } else if (v.mode == 2) { // signed 8-bit PCM
        out = static_cast<s8>(rom_byte(v.position / 2)) * 256;
        v.position += 2;
        if (v.looping && v.position >= v.loop_end && v.keyon) v.position = v.loop_start;
    } else { // 16-bit PCM, low byte first
        out = static_cast<s16>((rom_byte(v.position / 2 + 1) << 8) + rom_byte(v.position / 2));
        v.position += 4;
        if (v.looping && v.position >= v.loop_end && v.keyon) v.position = v.loop_start;
    }
    if (v.position >= v.stop) end_voice(v, index);
    return out;
}

void Ymz280b::next_sample(s32& left, s32& right) {
    s32 l = 0, r = 0;
    for (int i = 0; i < kNumVoices; ++i) {
        Voice& v = st_.voice[i];
        if (!v.playing && v.curr_sample == 0 && v.last_sample == 0) {
            v.output_pos = kFracOne; // the next note plays immediately
            continue;
        }
        if (v.output_pos >= kFracOne) {
            v.output_pos -= kFracOne;
            v.last_sample = v.curr_sample;
            if (v.playing) {
                v.curr_sample = decode(v, i);
            } else { // end of voice: the signal returns to 0 without abrupt cuts
                s32 t = v.curr_sample;
                v.curr_sample = (t < 0) ? -((-t * 15) >> 4) : (t * 15) >> 4;
            }
        }
        const s32 interp = (v.last_sample * (kFracOne - v.output_pos) + v.curr_sample * v.output_pos) >> kFracBits;
        v.output_pos += v.output_step;
        l += interp * v.output_left / 512;
        r += interp * v.output_right / 512;
    }
    left = l;
    right = r;
}

} // namespace cave
