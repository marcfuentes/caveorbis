#include "ymz770c.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace cave {

namespace {

// Fallback ADPCM step table for raw non-AMMS-A test streams
constexpr int kAmmsStep[8] = { 230, 230, 230, 230, 307, 409, 512, 614 };

// ISO/IEC 11172-3 Layer II bitrate table (kbps) for MPEG-1
constexpr u32 kMp2Bitrates[16] = {
    0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 0
};

// Sample rates (Hz)
constexpr u32 kMp2SampleRates[4] = { 44100, 48000, 32000, 16000 };

// Layer II scale factor table (63 entries, C = 2.0 * 2^(-i/3))
struct Mp2Tables {
    float scalefactors[64]{};
    float synth_cos[32][64]{};
    float synth_win[512]{};
    bool initialized = false;

    void init_once() {
        if (initialized) return;
        for (int i = 0; i < 64; ++i) {
            scalefactors[i] = static_cast<float>(std::pow(2.0, 1.0 - static_cast<double>(i) / 3.0));
        }
        constexpr double kPi = 3.14159265358979323846;
        for (int i = 0; i < 64; ++i) {
            for (int k = 0; k < 32; ++k) {
                synth_cos[k][i] = static_cast<float>(std::cos((16.0 + i) * (2.0 * k + 1.0) * (kPi / 64.0)));
            }
        }
        for (int i = 0; i < 512; ++i) {
            synth_win[i] = static_cast<float>(std::sin(kPi * (i + 0.5) / 512.0)) * 0.5f;
        }
        initialized = true;
    }
};

Mp2Tables g_mp2_tables;

struct BitReader {
    const u8* data = nullptr;
    std::size_t size = 0;
    std::size_t bit_pos = 0;

    u32 read_bits(int n) {
        u32 val = 0;
        for (int i = 0; i < n; ++i) {
            const std::size_t byte_idx = bit_pos >> 3;
            const int bit_idx = 7 - static_cast<int>(bit_pos & 7);
            const u32 b = (byte_idx < size) ? ((data[byte_idx] >> bit_idx) & 1u) : 0u;
            val = (val << 1) | b;
            bit_pos++;
        }
        return val;
    }
};

} // namespace

void Ymz770c::init(const u8* sound_rom, std::size_t rom_size) {
    g_mp2_tables.init_once();
    rom_ = sound_rom;
    rom_size_ = rom_size;
    reset();
}

void Ymz770c::reset() {
    std::memset(ch_, 0, sizeof(ch_));
    cur_reg_ = 0;
    main_vol_ = 255;
    lpf_l_ = 0.0f;
    lpf_r_ = 0.0f;
}

void Ymz770c::write_reg(u32 offset, u8 val) {
    if ((offset & 1) == 0) {
        cur_reg_ = val;
        return;
    }
    if (cur_reg_ == 0x80) {
        main_vol_ = val;
        return;
    }
    if (cur_reg_ < 0x40) {
        const int c = (cur_reg_ >> 2) & 15;
        const int sub = cur_reg_ & 3;
        if (sub == 0) ch_[c].phrase = (ch_[c].phrase & 0xFF00u) | val;
        else if (sub == 1) ch_[c].phrase = (ch_[c].phrase & 0x00FFu) | (static_cast<u16>(val) << 8);
        else if (sub == 2) ch_[c].volume = val;
        else if (sub == 3) {
            ch_[c].active = (val & 0x80) != 0;
            ch_[c].loop = (val & 0x40) != 0;
            if (ch_[c].active && rom_ && rom_size_ >= 8) {
                const std::size_t tbl_ofs = (static_cast<std::size_t>(ch_[c].phrase) * 4u) % (rom_size_ - 4);
                const u32 ptr = (static_cast<u32>(rom_[tbl_ofs + 1]) << 16) |
                                (static_cast<u32>(rom_[tbl_ofs + 2]) << 8) |
                                 static_cast<u32>(rom_[tbl_ofs + 3]);
                ch_[c].start_addr = (ptr < rom_size_) ? ptr : static_cast<u32>(tbl_ofs % rom_size_);
                ch_[c].addr = ch_[c].start_addr;
                ch_[c].phase = 0.0;
                ch_[c].pcm_pos = 0;
                ch_[c].pcm_len = 0;
                ch_[c].synth_offset = 0;
                std::memset(ch_[c].synth_v, 0, sizeof(ch_[c].synth_v));
                ch_[c].is_amms_frame = (ch_[c].addr + 4 <= rom_size_) &&
                                       (rom_[ch_[c].addr] == 0xFF && (rom_[ch_[c].addr + 1] & 0xE0u) == 0xE0u);
                if (ch_[c].is_amms_frame) {
                    decode_amms_frame(ch_[c]);
                }
            }
        }
    }
}

bool Ymz770c::decode_amms_frame(Channel& ch) {
    if (!rom_ || ch.addr + 4 > rom_size_) return false;
    const u32 hdr = (static_cast<u32>(rom_[ch.addr]) << 24) |
                    (static_cast<u32>(rom_[ch.addr + 1]) << 16) |
                    (static_cast<u32>(rom_[ch.addr + 2]) << 8) |
                     static_cast<u32>(rom_[ch.addr + 3]);
    if ((hdr & 0xFFE00000u) != 0xFFE00000u) return false;

    const u32 br_idx = (hdr >> 12) & 0xFu;
    const u32 sr_idx = (hdr >> 10) & 0x3u;
    const u32 pad = (hdr >> 9) & 0x1u;
    const u32 bitrate = kMp2Bitrates[br_idx] * 1000u;
    const u32 srate = kMp2SampleRates[sr_idx];
    if (bitrate == 0 || srate == 0) return false;

    const u32 frame_bytes = std::max<u32>(16u, (144u * bitrate) / srate + pad);
    if (ch.addr + frame_bytes > rom_size_) return false;

    BitReader br{ rom_ + ch.addr + 4, frame_bytes - 4, 0 };

    constexpr int kSubbands = 24;
    u8 alloc[kSubbands]{};
    u8 scfsi[kSubbands]{};
    u8 scf[kSubbands][3]{};

    for (int sb = 0; sb < kSubbands; ++sb) {
        const int bits = (sb < 3) ? 4 : ((sb < 11) ? 4 : 3);
        alloc[sb] = static_cast<u8>(br.read_bits(bits));
    }
    for (int sb = 0; sb < kSubbands; ++sb) {
        if (alloc[sb] != 0) scfsi[sb] = static_cast<u8>(br.read_bits(2));
    }
    for (int sb = 0; sb < kSubbands; ++sb) {
        if (alloc[sb] == 0) continue;
        scf[sb][0] = static_cast<u8>(br.read_bits(6) & 63);
        if (scfsi[sb] == 0) {
            scf[sb][1] = static_cast<u8>(br.read_bits(6) & 63);
            scf[sb][2] = static_cast<u8>(br.read_bits(6) & 63);
        } else if (scfsi[sb] == 1) {
            scf[sb][1] = scf[sb][0];
            scf[sb][2] = static_cast<u8>(br.read_bits(6) & 63);
        } else if (scfsi[sb] == 3) {
            scf[sb][1] = static_cast<u8>(br.read_bits(6) & 63);
            scf[sb][2] = scf[sb][1];
        } else {
            scf[sb][1] = scf[sb][0];
            scf[sb][2] = scf[sb][0];
        }
    }

    float sb_samples[32]{};
    u32 out_idx = 0;
    for (int gr = 0; gr < 12; ++gr) {
        const int part = gr / 4;
        for (int s = 0; s < 3; ++s) {
            std::memset(sb_samples, 0, sizeof(sb_samples));
            for (int sb = 0; sb < kSubbands; ++sb) {
                if (alloc[sb] == 0) continue;
                const int qbits = std::min(15, static_cast<int>(alloc[sb]) + 1);
                const u32 q = br.read_bits(qbits);
                const u32 levels = 1u << qbits;
                const float norm = (2.0f * static_cast<float>(q) / static_cast<float>(levels - 1u)) - 1.0f;
                sb_samples[sb] = norm * g_mp2_tables.scalefactors[scf[sb][part]];
            }

            ch.synth_offset = (ch.synth_offset - 64u) & 1023u;
            for (int i = 0; i < 64; ++i) {
                float sum = 0.0f;
                for (int k = 0; k < kSubbands; ++k) {
                    sum += sb_samples[k] * g_mp2_tables.synth_cos[k][i];
                }
                ch.synth_v[(ch.synth_offset + i) & 1023u] = sum;
            }
            for (int j = 0; j < 32; ++j) {
                float pcm = 0.0f;
                for (int i = 0; i < 16; ++i) {
                    const u32 v_idx = (ch.synth_offset + j + ((i & 1) ? (64 * i + 32) : (64 * i))) & 1023u;
                    pcm += ch.synth_v[v_idx] * g_mp2_tables.synth_win[i * 32 + j];
                }
                const s32 clamped = std::clamp(static_cast<s32>(pcm * 16384.0f), -32768, 32767);
                ch.pcm_buf[out_idx++] = static_cast<s16>(clamped);
            }
        }
    }

    ch.pcm_pos = 0;
    ch.pcm_len = out_idx;
    ch.addr += frame_bytes;
    return true;
}

void Ymz770c::generate_samples(s16* out_stereo, std::size_t frames, double sample_rate, bool la4708_filter) {
    if (!out_stereo || frames == 0) return;
    std::memset(out_stereo, 0, frames * 2 * sizeof(s16));
    if (!rom_ || rom_size_ == 0) return;

    const double step = 32000.0 / sample_rate;
    constexpr float kAlpha = 0.45f; // LA4708 JAMMA cabinet low-pass filter

    for (std::size_t i = 0; i < frames; ++i) {
        s32 mix = 0;
        for (int c = 0; c < 16; ++c) {
            auto& ch = ch_[c];
            if (!ch.active) continue;

            if (ch.is_amms_frame) {
                if (ch.pcm_pos >= ch.pcm_len) {
                    if (!decode_amms_frame(ch)) {
                        if (ch.loop) {
                            ch.addr = ch.start_addr;
                            if (!decode_amms_frame(ch)) { ch.active = false; continue; }
                        } else {
                            ch.active = false;
                            continue;
                        }
                    }
                }
                const s32 s = (static_cast<s32>(ch.pcm_buf[ch.pcm_pos]) * ch.volume) >> 8;
                mix += s;
                ch.phase += step;
                while (ch.phase >= 1.0) {
                    ch.phase -= 1.0;
                    ch.pcm_pos++;
                }
            } else {
                const std::size_t idx = ch.addr + static_cast<std::size_t>(ch.phase);
                if (idx >= rom_size_) {
                    if (ch.loop) { ch.addr = ch.start_addr; ch.phase = 0.0; }
                    else ch.active = false;
                    continue;
                }
                const u8 byte = rom_[idx];
                const u8 nib = (static_cast<u64>(ch.phase * 2.0) & 1u) ? (byte & 0x0F) : (byte >> 4);
                const s32 delta = ((2 * (nib & 7) + 1) * kAmmsStep[nib & 7]) >> 2;
                const s32 s = ((nib & 8) ? -delta : delta) * ch.volume >> 8;
                mix += s;
                ch.phase += step * 0.5;
            }
        }
        mix = (mix * main_vol_) >> 8;
        float mono = static_cast<float>(std::clamp(mix, -32768, 32767));
        if (la4708_filter) {
            lpf_l_ += kAlpha * (mono - lpf_l_);
            mono = lpf_l_;
        }
        const s16 out = static_cast<s16>(std::clamp(static_cast<s32>(mono), -32768, 32767));
        out_stereo[i * 2 + 0] = out;
        out_stereo[i * 2 + 1] = out;
    }
}

} // namespace cave
