#pragma once

#include "types.hpp"
#include "../machines/machine_interface.hpp"
#include <cstddef>
#include <vector>

namespace cave {

// Pre-allocated circular RAM Rewind buffer (120-300 LZ4 snapshots, zero hot allocations)
class RewindBuffer {
public:
    void init(std::size_t max_slots = 180, std::size_t max_raw_bytes = 20 * 1024 * 1024);
    void reset();

    bool push(const MachineInterface& machine);
    bool pop(MachineInterface& machine);

    std::size_t count() const { return count_; }
    std::size_t capacity() const { return slots_.size(); }

private:
    struct Slot {
        std::vector<u8> lz4_data;
        u32 compressed_size = 0;
        u32 raw_size = 0;
    };

    std::vector<Slot> slots_;
    std::vector<u8> raw_scratch_;
    std::size_t head_ = 0;
    std::size_t count_ = 0;
};

} // namespace cave
