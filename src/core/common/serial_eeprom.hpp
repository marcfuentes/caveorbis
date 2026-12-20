#pragma once

#include "types.hpp"
#include <array>
#include <cstdio>
#include <cstring>
#include <string>

namespace cave {

// 93C46 (64 x 16-bit = 128 bytes) 3-wire serial EEPROM + RTC status bits at 0x10C00000
class SerialEeprom93C46 {
public:
    static constexpr std::size_t kWords = 64;

    void reset() {
        cs_ = false;
        sk_ = false;
        di_ = false;
        do_bit_ = true;
        write_enabled_ = false;
        state_ = State::Idle;
        shift_in_ = 0;
        shift_bits_ = 0;
        shift_out_ = 0;
        out_bits_ = 0;
        addr_ = 0;
    }

    void clear_memory() {
        mem_.fill(0xFFFFu);
    }

    bool load_from_file(const std::string& path) {
        if (path.empty()) return false;
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return false;
        const std::size_t n = std::fread(mem_.data(), sizeof(u16), kWords, f);
        std::fclose(f);
        return n == kWords;
    }

    bool save_to_file(const std::string& path) const {
        if (path.empty()) return false;
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        const std::size_t n = std::fwrite(mem_.data(), sizeof(u16), kWords, f);
        std::fclose(f);
        return n == kWords;
    }

    void write_lines(bool cs, bool sk, bool di) {
        const bool rising_sk = (!sk_ && sk);
        if (!cs) {
            cs_ = false;
            sk_ = sk;
            di_ = di;
            state_ = State::Idle;
            shift_in_ = 0;
            shift_bits_ = 0;
            out_bits_ = 0;
            do_bit_ = true; // Ready
            return;
        }

        cs_ = true;
        di_ = di;
        if (rising_sk) {
            on_clock_rising();
        }
        sk_ = sk;
    }

    bool read_do() const { return do_bit_; }

    u16 word(std::size_t idx) const { return (idx < kWords) ? mem_[idx] : 0xFFFFu; }
    void set_word(std::size_t idx, u16 val) { if (idx < kWords) mem_[idx] = val; }

private:
    enum class State {
        Idle,
        WaitOpcode,
        ReadData,
        WriteData
    };

    void on_clock_rising() {
        if (state_ == State::Idle) {
            if (di_) {
                // Start bit received
                state_ = State::WaitOpcode;
                shift_in_ = 0;
                shift_bits_ = 0;
            }
            return;
        }

        if (state_ == State::WaitOpcode) {
            shift_in_ = (shift_in_ << 1) | (di_ ? 1u : 0u);
            shift_bits_++;
            if (shift_bits_ == 8) {
                // 2-bit opcode + 6-bit address
                const u8 op = static_cast<u8>((shift_in_ >> 6) & 0x3u);
                addr_ = static_cast<u8>(shift_in_ & 0x3Fu);
                if (op == 0x2u) { // READ
                    shift_out_ = mem_[addr_];
                    out_bits_ = 16;
                    do_bit_ = false; // Dummy 0 bit before data
                    state_ = State::ReadData;
                } else if (op == 0x1u) { // WRITE
                    shift_in_ = 0;
                    shift_bits_ = 0;
                    state_ = State::WriteData;
                } else if (op == 0x3u) { // ERASE
                    if (write_enabled_) mem_[addr_] = 0xFFFFu;
                    state_ = State::Idle;
                    do_bit_ = true;
                } else { // op == 0x0: EWEN / EWDS / ERAL / WRAL
                    const u8 sub = (addr_ >> 4) & 0x3u;
                    if (sub == 0x3u) write_enabled_ = true;
                    else if (sub == 0x0u) write_enabled_ = false;
                    else if (sub == 0x2u && write_enabled_) mem_.fill(0xFFFFu);
                    state_ = State::Idle;
                    do_bit_ = true;
                }
            }
            return;
        }

        if (state_ == State::ReadData) {
            if (out_bits_ > 0) {
                out_bits_--;
                do_bit_ = ((shift_out_ >> out_bits_) & 1u) != 0;
                if (out_bits_ == 0) {
                    state_ = State::Idle;
                }
            }
            return;
        }

        if (state_ == State::WriteData) {
            shift_in_ = (shift_in_ << 1) | (di_ ? 1u : 0u);
            shift_bits_++;
            if (shift_bits_ == 16) {
                if (write_enabled_) {
                    mem_[addr_] = static_cast<u16>(shift_in_ & 0xFFFFu);
                }
                state_ = State::Idle;
                do_bit_ = true;
            }
        }
    }

    std::array<u16, kWords> mem_{};
    bool cs_ = false;
    bool sk_ = false;
    bool di_ = false;
    bool do_bit_ = true;
    bool write_enabled_ = false;
    State state_ = State::Idle;
    u32 shift_in_ = 0;
    u32 shift_bits_ = 0;
    u16 shift_out_ = 0;
    u32 out_bits_ = 0;
    u8 addr_ = 0;
};

} // namespace cave
