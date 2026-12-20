#pragma once
// Helpers shared by the tests: a synthetic (but structurally valid) CV1000 ROM set and a tiny machine.
#include "../src/core/common/rom_loader.hpp"
#include "../src/core/machines/machine_interface.hpp"
#include <cstring>
#include <vector>

namespace cave::testing {

// A CV1000-B set with real sizes whose program is `bra .; nop` forever: the CPU runs, the blitter and sound stay idle.
inline void add_synthetic_cv1k_set(RomArchive& arch) {
    std::vector<u8> prog(0x200000, 0);
    for (std::size_t i = 0; i + 3 < prog.size(); i += 4) { // word-swapped dump: 0xAFFE, 0x0009
        prog[i] = 0xFE; prog[i + 1] = 0xAF; prog[i + 2] = 0x09; prog[i + 3] = 0x00;
    }
    arch.add_entry("test_u4", std::move(prog));
    arch.add_entry("test_u2", std::vector<u8>(65536u * (2048u + 64u), 0xFF)); // NAND: 65536 pages of 2112 bytes
    arch.add_entry("u23", std::vector<u8>(0x400000, 0));
    arch.add_entry("u24", std::vector<u8>(0x400000, 0));
}

// A machine whose whole state is a counter: for testing the rewind buffer without a game
class CounterMachine final : public MachineInterface {
public:
    bool load_rom(const RomArchive&, const std::string&) override { return true; }
    void reset() override { counter = 0; }
    void run_frame(u16, u16, const MachineConfig&) override { ++counter; }
    void generate_audio(s16* out, std::size_t n) override { std::memset(out, 0, n * 4); }
    const u16* framebuffer_rgb555() const override { return fb_.data(); }
    u32 width() const override { return 320; }
    u32 height() const override { return 240; }
    double native_refresh_hz() const override { return 60.0; }
    Orientation default_orientation() const override { return Orientation::Yoko; }
    std::size_t state_size() const override { return sizeof(counter); }
    bool serialize_state(std::vector<u8>& out) const override {
        out.resize(sizeof(counter));
        std::memcpy(out.data(), &counter, sizeof(counter));
        return true;
    }
    bool deserialize_state(const std::vector<u8>& in) override {
        if (in.size() != sizeof(counter)) return false;
        std::memcpy(&counter, in.data(), sizeof(counter));
        return true;
    }
    u64 counter = 0;

private:
    std::vector<u16> fb_ = std::vector<u16>(320 * 240, 0);
};

} // namespace cave::testing
