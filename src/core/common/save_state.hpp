#pragma once

#include "types.hpp"
#include <vector>
#include <string>

namespace cave {

struct SaveStateSlot {
    bool valid = false;
    u64 frame_number = 0;
    std::vector<u8> raw_state;        // Pre-allocated for <5ms RAM Practice Mode
    std::vector<u8> compressed_lz4;   // For async Thread_IO disk persistence
};

class SaveStateManager {
public:
    static constexpr std::size_t kNumSlots = 10;

    void reserve_for_board(std::size_t max_state_bytes);
    bool save_to_ram(std::size_t slot_idx, u64 frame_num, const void* data, std::size_t size);
    bool load_from_ram(std::size_t slot_idx, std::vector<u8>& out_data) const;
    bool compress_and_write(std::size_t slot_idx, const std::string& file_path);
    bool read_and_decompress(std::size_t slot_idx, const std::string& file_path);

    const SaveStateSlot& slot(std::size_t idx) const { return slots_[idx]; }

private:
    SaveStateSlot slots_[kNumSlots]{};
};

} // namespace cave
