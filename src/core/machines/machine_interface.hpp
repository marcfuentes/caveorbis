#pragma once

#include "../common/types.hpp"
#include "../common/rom_loader.hpp"
#include <memory>
#include <vector>
#include <string>

namespace cave {

struct MachineConfig {
    SlowdownMode slowdown = SlowdownMode::AuthenticHardware;
    bool headless = false;       // Used during Run-Ahead speculative frames
    bool la4708_filter = true;   // CV1000 JAMMA low-pass filter
    u32 dip_switches = 0;
};

class MachineInterface {
public:
    virtual ~MachineInterface() = default;

    virtual bool load_rom(const RomArchive& archive, const std::string& set_name) = 0;
    virtual void reset() = 0;
    // Writes what the game keeps between runs (settings, high scores), if it has changed
    virtual void flush_saves() {}

    // Executes one arcade frame; writes RGB555 pixels to fb_out (width x height)
    virtual void run_frame(u16 input_p1, u16 input_p2, const MachineConfig& cfg) = 0;

    // Whether a frame run with cfg.headless leaves the next frames' pictures as they would have been (a board that draws
    // into memory it keeps cannot leave a frame undrawn)
    virtual bool can_skip_drawing() const { return false; }

    // Audio output (48 kHz stereo PCM interleaved or native mono/stereo samples)
    virtual void generate_audio(s16* out_stereo_48k, std::size_t num_frames) = 0;

    virtual const u16* framebuffer_rgb555() const = 0;
    virtual u32 width() const = 0;
    virtual u32 height() const = 0;
    virtual double native_refresh_hz() const = 0;
    virtual Orientation default_orientation() const = 0;

    // Deterministic serialization for Save States & Run-Ahead
    virtual std::size_t state_size() const = 0;
    virtual bool serialize_state(std::vector<u8>& out) const = 0;
    virtual bool deserialize_state(const std::vector<u8>& in) = 0;
};

std::unique_ptr<MachineInterface> create_cv1k_machine();

} // namespace cave
