#pragma once
#include "../common/types.hpp"

namespace cave {

class Igs027aSim {
public:
    void reset(u32 game_id);
    void write_shared(u32 offset, u16 val);
    u16  read_shared(u32 offset) const;

private:
    void process_command(u16 cmd);

    u32 game_id_ = 0;
    u16 cmd_latch_ = 0;
    u16 shared_ram_[2048]{};
};

} // namespace cave
