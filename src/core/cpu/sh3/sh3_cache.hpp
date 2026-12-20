#pragma once

#include "../../common/types.hpp"
#include <array>

namespace cave {

// HD6417709S 8 KB unified single-port 4-way set-associative cache (128 sets x 4 ways x 16 bytes)
class Sh3Cache {
public:
    static constexpr u32 kNumSets = 128;
    static constexpr u32 kNumWays = 4;
    static constexpr u32 kLineSize = 16;

    void reset();

    // Returns true on cache hit; outputs penalty cycles for single-port contention / miss
    bool access(u32 phys_addr, bool is_write, u32& out_penalty_cycles,
                u64 current_cycle = 0, u32 wcr1 = 0x0AAAu, u32 wcr2 = 0xFFFFu);

    // Instruction fetch (every 2 16-bit instructions = 1 32-bit fetch)
    bool access_ifetch(u32 vaddr, u64 current_cycle, u32 wcr1, u32 wcr2, u32& out_penalty_cycles);

    // WCR wait-state penalty for P2 uncached accesses
    static u32 uncached_wcr_penalty(u32 phys_addr, bool is_write, u32 width_bytes, u32 wcr1, u32 wcr2);

    void flush_all();
    void handle_memory_mapped_write(u32 vaddr, u32 val);

    static bool is_uncached_region(u32 vaddr) {
        // P2 (0xA0000000 - 0xBFFFFFFF) or P4 (0xE0000000 - 0xFFFFFFFF)
        return (vaddr >= 0xA0000000u && vaddr < 0xC0000000u) || (vaddr >= 0xE0000000u);
    }

    static u32 virt_to_phys(u32 vaddr) {
        return vaddr & 0x1FFFFFFFu;
    }

private:
    struct Line {
        u32 tag = 0;
        bool valid = false;
        bool dirty = false;
        u8 lru = 0;
    };

    std::array<std::array<Line, kNumWays>, kNumSets> lines_{};
    u64 last_access_cycle_ = ~0ULL;
    u32 last_ifetch_word_ = 0xFFFFFFFFu;
};

} // namespace cave
