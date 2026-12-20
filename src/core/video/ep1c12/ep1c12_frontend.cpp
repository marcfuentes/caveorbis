#include "ep1c12_frontend.hpp"
#include <algorithm>
#include <cstring>

namespace cave {

void Ep1c12Frontend::reset() {
    std::memset(regs_, 0, sizeof(regs_));
    busy_cycles_remaining_ = 0;
    last_src_page_ = 0xFFFFFFFFu;
    irq_pending_ = false;
}

void Ep1c12Frontend::write_reg(u32 offset, u32 val) {
    const u32 idx = (offset >> 2);
    if (idx < 24) regs_[idx] = val;
}

u32 Ep1c12Frontend::read_reg(u32 offset) const {
    if (offset == 0x00) {
        return is_busy() ? 1u : 0u;
    }
    const u32 idx = (offset >> 2);
    return (idx < 24) ? regs_[idx] : 0u;
}

u32 Ep1c12Frontend::submit_command(const Ep1c12BlitCommand& cmd, SlowdownMode mode) {
    const u32 pixels = cmd.width * cmd.height;
    // Authentic EP1C12 timing:
    // - Base per-pixel cost depends on blend mode (opaque vs alpha/tint read-modify-write)
    // - Bus request gaps every 32 pixels
    // - DDR VRAM 2 KB row/page crossing penalty
    const bool uses_rmw = (!cmd.is_fill && (cmd.alpha < 0xFF || cmd.tint_r != 0x20 || cmd.tint_g != 0x20 || cmd.tint_b != 0x20));
    const u32 per_pixel_num = uses_rmw ? 2u : 3u;
    const u32 per_pixel_den = uses_rmw ? 1u : 2u; // 2.0 cycles/px for RMW, 1.5 cycles/px for opaque
    const u32 bus_gaps = (pixels / 32u) * 4u;

    const u32 src_page = cmd.src_addr >> 11; // 2 KB DDR row
    const u32 end_page = (cmd.src_addr + pixels * 2u) >> 11;
    const u32 page_crossings = (src_page != last_src_page_ ? 1u : 0u) + (end_page > src_page ? (end_page - src_page) : 0u);
    last_src_page_ = end_page;
    const u32 ddr_penalty = page_crossings * 6u;

    u32 blit_cycles = 24u + (pixels * per_pixel_num) / per_pixel_den + bus_gaps + ddr_penalty;
    u32 stolen = 8u + (pixels / 4u) + (ddr_penalty / 2u);

    if (mode == SlowdownMode::Reduced) {
        blit_cycles /= 2u;
        stolen /= 2u;
    } else if (mode == SlowdownMode::None) {
        blit_cycles = 4u;
        stolen = 0u;
    }

    busy_cycles_remaining_ += blit_cycles;
    return stolen;
}

void Ep1c12Frontend::advance_cycles(u32 cpu_cycles) {
    if (busy_cycles_remaining_ > 0) {
        if (cpu_cycles >= busy_cycles_remaining_) {
            busy_cycles_remaining_ = 0;
            irq_pending_ = true;
        } else {
            busy_cycles_remaining_ -= cpu_cycles;
        }
    }
}

} // namespace cave
