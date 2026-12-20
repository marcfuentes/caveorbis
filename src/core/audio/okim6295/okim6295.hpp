#pragma once
#include "../../common/types.hpp"
#include <cstddef>

namespace cave {

// OKI M6295: 4 ADPCM voices, with the sample banks the NMK112 chip adds (DonPachi).
class OkiM6295 {
public:
    // State serializable with memcpy
    struct Voice {
        u32 base = 0;
        u32 sample = 0;
        u32 count = 0;
        s32 signal = 0;
        s32 step = 0;
        s32 volume = 0; // 0..32
        bool playing = false;
    };
    struct State {
        Voice voices[4]{};
        s32 command = -1;
        u8 bank[4]{};
        s32 prev = 0;
        s32 cur = 0;
        double phase = 0.0;
    };

    // paged_table: the 4 blocks of 256 bytes of the phrase table follow the banks too
    void init(const u8* rom_data, std::size_t rom_size, double native_hz, bool paged_table);
    void reset();
    void set_bank(u32 slot, u8 bank) { st_.bank[slot & 3] = bank; }
    void write(u8 data);
    u8 read_status() const;
    // Advances 1/48000 s and returns the voice mix (approx. -8192..8191)
    s32 next_sample_48k();

    State& state() { return st_; }
    const State& state() const { return st_; }

private:
    u8 read_rom(u32 addr) const;
    s32 clock();

    const u8* rom_ = nullptr;
    std::size_t rom_size_ = 0;
    double step_ = 0.0;
    bool paged_table_ = false;
    State st_{};
};

} // namespace cave
