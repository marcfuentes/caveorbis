#include "okim6295.hpp"
#include <algorithm>

namespace cave {

namespace {
constexpr int kStep[49] = {
    16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,
    157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,
    963,1060,1166,1282,1411,1552
};
constexpr int kIndexShift[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
constexpr u8 kVolume[16] = {0x20, 0x16, 0x10, 0x0B, 0x08, 0x06, 0x04, 0x03, 0x02, 0, 0, 0, 0, 0, 0, 0};
} // namespace

void OkiM6295::init(const u8* rom_data, std::size_t rom_size, double native_hz, bool paged_table) {
    rom_ = rom_data;
    rom_size_ = rom_size;
    step_ = native_hz / 48000.0;
    paged_table_ = paged_table;
    reset();
}

void OkiM6295::reset() { st_ = State{}; }

u8 OkiM6295::read_rom(u32 addr) const {
    const std::size_t pages = rom_size_ >> 16;
    if (!rom_ || pages == 0) return 0;
    addr &= 0x3FFFF;
    const u32 slot = (paged_table_ && addr < 0x400) ? (addr >> 8) : (addr >> 16);
    return rom_[(static_cast<std::size_t>(st_.bank[slot] % pages) << 16) | (addr & 0xFFFF)];
}

void OkiM6295::write(u8 data) {
    if (st_.command >= 0) {
        const u32 tbl = static_cast<u32>(st_.command) * 8u;
        st_.command = -1;
        for (int i = 0; i < 4; ++i) {
            Voice& v = st_.voices[i];
            if (!(data & (0x10 << i)) || v.playing) continue;
            auto rd24 = [&](u32 a) {
                return ((static_cast<u32>(read_rom(a)) << 16) | (static_cast<u32>(read_rom(a + 1)) << 8) |
                        read_rom(a + 2)) & 0x3FFFFu;
            };
            const u32 start = rd24(tbl);
            const u32 stop = rd24(tbl + 3);
            if (start >= stop) continue;
            v = Voice{};
            v.playing = true;
            v.base = start;
            v.count = 2 * (stop - start + 1);
            v.volume = kVolume[data & 0x0F];
        }
    } else if (data & 0x80) {
        st_.command = data & 0x7F;
    } else {
        for (int i = 0; i < 4; ++i) {
            if (data & (0x08 << i)) st_.voices[i].playing = false;
        }
    }
}

u8 OkiM6295::read_status() const {
    u8 s = 0xF0;
    for (int i = 0; i < 4; ++i) {
        if (st_.voices[i].playing) s |= static_cast<u8>(1u << i);
    }
    return s;
}

s32 OkiM6295::clock() {
    s32 mix = 0;
    for (Voice& v : st_.voices) {
        if (!v.playing) continue;
        const u8 byte = read_rom(v.base + v.sample / 2);
        const u8 nib = (v.sample & 1) ? (byte & 0x0F) : (byte >> 4);
        const int ss = kStep[v.step];
        int diff = ss >> 3;
        if (nib & 1) diff += ss >> 2;
        if (nib & 2) diff += ss >> 1;
        if (nib & 4) diff += ss;
        v.signal = std::clamp(v.signal + ((nib & 8) ? -diff : diff), -2048, 2047);
        v.step = std::clamp(v.step + kIndexShift[nib & 7], 0, 48);
        mix += v.signal * v.volume / 32;
        if (++v.sample >= v.count) v.playing = false;
    }
    return mix;
}

s32 OkiM6295::next_sample_48k() {
    st_.phase += step_;
    while (st_.phase >= 1.0) {
        st_.phase -= 1.0;
        st_.prev = st_.cur;
        st_.cur = clock();
    }
    return st_.prev + static_cast<s32>((st_.cur - st_.prev) * st_.phase);
}

} // namespace cave
