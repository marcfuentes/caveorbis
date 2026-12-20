#pragma once
#include "../../common/types.hpp"

namespace cave {

struct Ep1c12BlitCommand {
    u32 src_addr = 0;      // Offset in 64 MB DDR VRAM
    s32 dst_x = 0;
    s32 dst_y = 0;
    u32 width = 0;
    u32 height = 0;
    u32 stride = 0;
    u8  alpha = 0xFF;      // 8-bit alpha
    u8  tint_r = 0x20;     // Hardware neutral = 0x20 (not 0x1F)
    u8  tint_g = 0x20;
    u8  tint_b = 0x20;
    bool flip_x = false;
    bool flip_y = false;
    bool transparent = true;
    bool is_fill = false;
    u16  fill_color = 0;
};

// Synchronous Core 0 Frontend: computes exact hardware bus cycle stealing & slowdown
class alignas(64) Ep1c12Frontend {
public:
    static constexpr double kRefreshHz = 60.01838; // 6.4 MHz / (407 * 262)

    void reset();
    void write_reg(u32 offset, u32 val);
    u32  read_reg(u32 offset) const;

    // Returns stolen SH-3 cycles for this command (authentic slowdown)
    u32 submit_command(const Ep1c12BlitCommand& cmd, SlowdownMode mode);
    void advance_cycles(u32 cpu_cycles);
    u32 next_event_cycles(u32 max_slice) const {
        if (busy_cycles_remaining_ > 0 && busy_cycles_remaining_ < max_slice) {
            return busy_cycles_remaining_;
        }
        return max_slice;
    }
    bool is_busy() const { return busy_cycles_remaining_ > 0; }
    u32 busy_cycles_remaining() const { return busy_cycles_remaining_; }
    bool consume_irq() {
        bool v = irq_pending_;
        irq_pending_ = false;
        return v;
    }

private:
    u32 regs_[24]{};
    u32 busy_cycles_remaining_ = 0;
    u32 last_src_page_ = 0xFFFFFFFFu;
    bool irq_pending_ = false;
};

} // namespace cave
