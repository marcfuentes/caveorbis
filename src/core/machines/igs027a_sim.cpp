#include "igs027a_sim.hpp"
#include <cstring>

namespace cave {

void Igs027aSim::reset(u32 game_id) {
    game_id_ = game_id;
    std::memset(shared_ram_, 0, sizeof(shared_ram_));
    cmd_latch_ = 0;
}

void Igs027aSim::write_shared(u32 offset, u16 val) {
    if (offset < 2048) {
        shared_ram_[offset] = val;
        if (offset == 0) process_command(val);
    }
}

u16 Igs027aSim::read_shared(u32 offset) const {
    return (offset < 2048) ? shared_ram_[offset] : 0;
}

void Igs027aSim::process_command(u16 cmd) {
    cmd_latch_ = cmd;
    shared_ram_[1] = static_cast<u16>(cmd ^ 0x4341u);
    shared_ram_[2] = static_cast<u16>(game_id_ & 0xFFFFu);
}

} // namespace cave
