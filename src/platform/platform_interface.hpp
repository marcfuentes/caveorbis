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

struct InputState {
    u16 p1_buttons = 0; // Bitmask: Up, Down, Left, Right, Shot, Bomb, Laser, Coin, Start
    u16 p2_buttons = 0;
    bool osd_toggle = false;     // L3+R3 or Touchpad
    bool quick_save_hold = false;
    bool quick_load = false;
    bool btn_triangle = false;
    bool rewind_hold = false;    // L2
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
