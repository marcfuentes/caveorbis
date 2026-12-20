#include "../platform_interface.hpp"
#include <chrono>
#include <thread>

#if defined(CAVEORBIS_PLATFORM_PS4)
#include <orbis/libkernel.h>
#include <pthread.h>
#include <unistd.h>
#endif

namespace cave {

bool PlatformThreads::pin_to_core(int core_id) {
#if defined(CAVEORBIS_PLATFORM_PS4)
    if (core_id < 0 || core_id > 5) return false;
    OrbisPthread self = scePthreadSelf();
    auto set_aff = reinterpret_cast<int (*)(OrbisPthread, u64)>(scePthreadSetaffinity);
    return set_aff(self, 1ull << core_id) == 0;
#else
    (void)core_id;
    return true;
#endif
}

u64 PlatformThreads::get_time_ns() {
#if defined(CAVEORBIS_PLATFORM_PS4)
    const u64 freq = sceKernelGetProcessTimeCounterFrequency();
    const u64 cnt = sceKernelGetProcessTimeCounter();
    return (freq > 0) ? (cnt * 1000000000ull) / freq : 0;
#else
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
#endif
}

void PlatformThreads::sleep_us(u32 us) {
#if defined(CAVEORBIS_PLATFORM_PS4)
    sceKernelUsleep(us);
#else
    std::this_thread::sleep_for(std::chrono::microseconds(us));
#endif
}

} // namespace cave
