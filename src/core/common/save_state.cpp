#include "save_state.hpp"
#include "lz4/lz4.h"
#include <cstdio>
#include <cstring>

namespace cave {

void SaveStateManager::reserve_for_board(std::size_t max_state_bytes) {
    // Do NOT pre-reserve memory: with CV1000 (~16 MB per state) reserving 10 RAW slots + 10 LZ4 buffers
    // used ~320 MB of flexible memory and on PS4 malloc failed -> abort() -> CE-34878-0.
    // Slots are allocated on demand in save_to_ram(); here only the previous game's are released.
    (void)max_state_bytes;
    for (auto& s : slots_) {
        std::vector<u8>().swap(s.raw_state);
        std::vector<u8>().swap(s.compressed_lz4);
        s.valid = false;
        s.frame_number = 0;
    }
}

bool SaveStateManager::save_to_ram(std::size_t slot_idx, u64 frame_num, const void* data, std::size_t size) {
    if (slot_idx >= kNumSlots || !data || size == 0) return false;
    auto& s = slots_[slot_idx];
    s.raw_state.resize(size);
    std::memcpy(s.raw_state.data(), data, size);
    s.frame_number = frame_num;
    s.valid = true;
    return true;
}

bool SaveStateManager::load_from_ram(std::size_t slot_idx, std::vector<u8>& out_data) const {
    if (slot_idx >= kNumSlots || !slots_[slot_idx].valid) return false;
    out_data = slots_[slot_idx].raw_state;
    return true;
}

bool SaveStateManager::compress_and_write(std::size_t slot_idx, const std::string& file_path) {
    if (slot_idx >= kNumSlots || !slots_[slot_idx].valid) return false;
    auto& s = slots_[slot_idx];
    const int src_size = static_cast<int>(s.raw_state.size());
    const int bound = LZ4_compressBound(src_size);
    s.compressed_lz4.resize(static_cast<std::size_t>(bound));
    const int comp_size = LZ4_compress_default(
        reinterpret_cast<const char*>(s.raw_state.data()),
        reinterpret_cast<char*>(s.compressed_lz4.data()),
        src_size,
        bound
    );
    if (comp_size <= 0) return false;

    FILE* f = std::fopen(file_path.c_str(), "wb");
    if (!f) return false;
    u32 header[2] = { static_cast<u32>(src_size), static_cast<u32>(comp_size) };
    std::fwrite(header, sizeof(u32), 2, f);
    std::fwrite(s.compressed_lz4.data(), 1, static_cast<std::size_t>(comp_size), f);
    std::fclose(f);
    return true;
}

bool SaveStateManager::read_and_decompress(std::size_t slot_idx, const std::string& file_path) {
    if (slot_idx >= kNumSlots) return false;
    FILE* f = std::fopen(file_path.c_str(), "rb");
    if (!f) return false;
    u32 header[2]{};
    if (std::fread(header, sizeof(u32), 2, f) != 2) {
        std::fclose(f);
        return false;
    }
    const u32 orig_size = header[0];
    const u32 comp_size = header[1];
    auto& s = slots_[slot_idx];
    s.compressed_lz4.resize(comp_size);
    if (std::fread(s.compressed_lz4.data(), 1, comp_size, f) != comp_size) {
        std::fclose(f);
        return false;
    }
    std::fclose(f);

    s.raw_state.resize(orig_size);
    const int dec = LZ4_decompress_safe(
        reinterpret_cast<const char*>(s.compressed_lz4.data()),
        reinterpret_cast<char*>(s.raw_state.data()),
        static_cast<int>(comp_size),
        static_cast<int>(orig_size)
    );
    if (dec != static_cast<int>(orig_size)) return false;
    s.valid = true;
    return true;
}

} // namespace cave
