#include "sh3_cache.hpp"

namespace cave {

void Sh3Cache::reset() {
    flush_all();
    last_access_cycle_ = ~0ULL;
    last_ifetch_word_ = 0xFFFFFFFFu;
}

void Sh3Cache::flush_all() {
    for (auto& set : lines_) {
        for (auto& way : set) {
            way.valid = false;
            way.dirty = false;
            way.tag = 0;
            way.lru = 0;
        }
    }
    last_ifetch_word_ = 0xFFFFFFFFu;
}

u32 Sh3Cache::uncached_wcr_penalty(u32 phys_addr, bool is_write, u32 width_bytes, u32 wcr1, u32 wcr2) {
    // SH-3 BSC Area mapping:
    // Area 0: 0x00000000-0x03FFFFFF (NOR)
    // Area 3: 0x0C000000-0x0FFFFFFF (SDRAM)
    // Area 4/5/6: 0x10000000-0x1FFFFFFF (NAND, YMZ770C, RTC/EEPROM, EP1C12)
    const u32 area = (phys_addr >> 26) & 0x7u;
    u32 wait_states = 2u;
    if (area == 3u) {
        // WCR2 bits [7:6] for Area 3 SDRAM
        wait_states = ((wcr2 >> 6) & 0x3u) + 2u;
    } else if (area == 0u) {
        wait_states = (wcr2 & 0x7u) + 2u;
    } else {
        // I/O areas use WCR1 wait bits
        wait_states = ((wcr1 >> ((area & 3u) * 2u)) & 0x3u) + 3u;
    }
    const u32 bus_beats = (width_bytes >= 4u) ? 2u : 1u;
    return wait_states + (is_write ? 1u : 0u) + (bus_beats - 1u);
}

bool Sh3Cache::access(u32 phys_addr, bool is_write, u32& out_penalty_cycles,
                      u64 current_cycle, u32 wcr1, u32 wcr2) {
    const u32 set_idx = (phys_addr >> 4) & (kNumSets - 1);
    const u32 tag = phys_addr >> 11;
    auto& set = lines_[set_idx];

    // Single-port unified cache: if instruction fetch or prior access used the port on this cycle, stall 1 cycle
    const bool port_collision = (last_access_cycle_ == current_cycle);
    last_access_cycle_ = current_cycle;

    for (u32 w = 0; w < kNumWays; ++w) {
        if (set[w].valid && set[w].tag == tag) {
            if (is_write) set[w].dirty = true;
            out_penalty_cycles = (is_write ? 1u : 0u) + (port_collision ? 1u : 0u);
            set[w].lru = 3;
            return true;
        }
    }

    // Cache miss: evict LRU way, fetch 16-byte line from SDRAM (4x 32-bit burst)
    u32 victim = 0;
    for (u32 w = 0; w < kNumWays; ++w) {
        if (!set[w].valid) { victim = w; break; }
        if (set[w].lru == 0) victim = w;
    }
    const bool writeback = set[victim].valid && set[victim].dirty;
    set[victim].valid = true;
    set[victim].tag = tag;
    set[victim].dirty = is_write;
    set[victim].lru = 3;
    for (u32 w = 0; w < kNumWays; ++w) {
        if (w != victim && set[w].lru > 0) set[w].lru--;
    }

    const u32 fill_pen = uncached_wcr_penalty(phys_addr, false, 4u, wcr1, wcr2) + 3u;
    const u32 wb_pen = writeback ? (uncached_wcr_penalty(phys_addr, true, 4u, wcr1, wcr2) + 3u) : 0u;
    out_penalty_cycles = fill_pen + wb_pen + (port_collision ? 1u : 0u);
    return false;
}

bool Sh3Cache::access_ifetch(u32 vaddr, u64 current_cycle, u32 wcr1, u32 wcr2, u32& out_penalty_cycles) {
    out_penalty_cycles = 0;
    const u32 phys = virt_to_phys(vaddr);
    if (is_uncached_region(vaddr)) {
        out_penalty_cycles = uncached_wcr_penalty(phys, false, 2u, wcr1, wcr2);
        return false;
    }
    // Every 2 16-bit instructions = 1 32-bit fetch from the unified single-port cache
    const u32 word_addr = phys & ~3u;
    if (word_addr == last_ifetch_word_) {
        return true; // Buffered in 32-bit instruction queue
    }
    last_ifetch_word_ = word_addr;
    return access(phys, false, out_penalty_cycles, current_cycle, wcr1, wcr2);
}

void Sh3Cache::handle_memory_mapped_write(u32 vaddr, u32 val) {
    (void)val;
    if (vaddr >= 0xF0000000u && vaddr <= 0xF0FFFFFFu) {
        const u32 set_idx = (vaddr >> 4) & (kNumSets - 1);
        for (auto& way : lines_[set_idx]) {
            way.valid = false;
            way.dirty = false;
        }
    }
}

} // namespace cave
