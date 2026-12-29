#pragma once

#include "../core/common/types.hpp"
#include <cstddef>

namespace cave {

struct JitRegion {
    void* rw_ptr = nullptr;   // Writable alias (emit x86-64 here)
    void* rx_ptr = nullptr;   // Executable alias (call/jump here)
    std::size_t size = 0;
    int rx_handle = -1;       // Orbis JIT shared memory handle
    int rw_handle = -1;       // Orbis JIT alias handle
    JitMode mode = JitMode::Interpreter;
};

class PlatformJIT {
public:
    static JitRegion allocate(std::size_t size);
    static void free(JitRegion& region);
    static void flush_icache(void* rx_ptr, std::size_t size);
};

class PlatformThreads {
public:
    // Pin current thread to specific PS4 L2 cluster core (0-5)
    static bool pin_to_core(int core_id);
    static u64 get_time_ns();
    static void sleep_us(u32 us);
};

} // namespace cave
