#pragma once

#include "sh3_state.hpp"
#include "x64_emitter.hpp"
#include "../../../platform/platform_interface.hpp"
#include <cstddef>
#include <unordered_map>

namespace cave {

struct JitBlockInfo {
    void* code_ptr = nullptr;
    std::size_t code_bytes = 0;
    u32 end_pc = 0;
    s32 static_cycles = 0;
    u32 insn_count = 0;
};

class Sh3JitX64 {
public:
    static constexpr std::size_t kCodeCacheSize = 16 * 1024 * 1024; // 16 MB

    bool init();
    void shutdown();
    void invalidate_range(u32 phys_start, u32 phys_end);
    void invalidate_all();

    // Compiles a basic block starting at start_pc; returns metadata (insn_count == 0 if unhandled)
    JitBlockInfo compile_block(const Sh3State& cpu, u32 start_pc);

    // Executes via compiled x86-64 block on x86-64 hosts, or falls back to sh3_step()
    void execute(Sh3State& cpu, s64 cycles);

    // Lockstep verifier: compares compiled block metadata/execution against sh3_interp
    bool verify_block_lockstep(const Sh3State& initial_state);

    JitMode mode() const { return region_.mode; }
    u32 compiled_block_count() const { return static_cast<u32>(blocks_.size()); }

private:
    JitRegion region_{};
    X64Emitter emitter_{};
    std::unordered_map<u32, JitBlockInfo> blocks_{};
};

} // namespace cave
