#include "rewind_buffer.hpp"
#include "lz4/lz4.h"

namespace cave {

void RewindBuffer::init(std::size_t max_slots, std::size_t max_raw_bytes) {
    slots_.resize(max_slots);
    raw_scratch_.reserve(max_raw_bytes);
    const int bound = LZ4_compressBound(static_cast<int>(max_raw_bytes));
    for (auto& s : slots_) {
        s.lz4_data.resize(static_cast<std::size_t>(bound > 0 ? bound : 1024));
        s.compressed_size = 0;
        s.raw_size = 0;
    }
    head_ = 0;
    count_ = 0;
}

void RewindBuffer::reset() {
    head_ = 0;
    count_ = 0;
}

bool RewindBuffer::push(const MachineInterface& machine) {
    if (slots_.empty()) return false;
    if (!machine.serialize_state(raw_scratch_)) return false;
    if (raw_scratch_.empty()) return false;

    auto& slot = slots_[head_];
    const int bound = LZ4_compressBound(static_cast<int>(raw_scratch_.size()));
    if (slot.lz4_data.size() < static_cast<std::size_t>(bound)) {
        slot.lz4_data.resize(static_cast<std::size_t>(bound));
    }

    const int comp_sz = LZ4_compress_default(
        reinterpret_cast<const char*>(raw_scratch_.data()),
        reinterpret_cast<char*>(slot.lz4_data.data()),
        static_cast<int>(raw_scratch_.size()),
        static_cast<int>(slot.lz4_data.size()));
    if (comp_sz <= 0) return false;

    slot.compressed_size = static_cast<u32>(comp_sz);
    slot.raw_size = static_cast<u32>(raw_scratch_.size());
    head_ = (head_ + 1) % slots_.size();
    if (count_ < slots_.size()) count_++;
    return true;
}

bool RewindBuffer::pop(MachineInterface& machine) {
    if (count_ == 0 || slots_.empty()) return false;
    head_ = (head_ + slots_.size() - 1) % slots_.size();
    count_--;

    const auto& slot = slots_[head_];
    raw_scratch_.resize(slot.raw_size);
    const int dec = LZ4_decompress_safe(
        reinterpret_cast<const char*>(slot.lz4_data.data()),
        reinterpret_cast<char*>(raw_scratch_.data()),
        static_cast<int>(slot.compressed_size),
        static_cast<int>(slot.raw_size));
    if (dec != static_cast<int>(slot.raw_size)) return false;

    return machine.deserialize_state(raw_scratch_);
}

} // namespace cave
