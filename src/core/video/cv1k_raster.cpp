#include "cv1k_raster.hpp"
#include "../../platform/platform_interface.hpp"

#if defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#endif

namespace cave {

namespace {

constexpr int kDrawCore = 2; // PS4: core 0 runs the emulation and core 4 the audio

// Both threads wait by looking and then sleeping for a moment. The waits are short and seldom, and this needs nothing
// of the system but a sleep
class Backoff {
public:
    explicit Backoff(u32 longest_us) : longest_us_(longest_us) {}
    void pause() {
        if (++turns_ <= 200) {
#if defined(__x86_64__) || defined(__i386__)
            _mm_pause();
#endif
            return;
        }
        PlatformThreads::sleep_us(us_);
        if (turns_ > 300 && us_ < longest_us_) us_ *= 2; // (nothing for a while: paused, or in the menu)
    }

private:
    u32 longest_us_;
    u32 turns_ = 0;
    u32 us_ = 50;
};

} // namespace

Cv1kRaster::Cv1kRaster(u16* vram) : vram_(vram), thread_([this] { run(); }) {}

Cv1kRaster::~Cv1kRaster() {
    stop_.store(true, std::memory_order_release);
    if (thread_.joinable()) thread_.join();
}

spelunk::NativeList* Cv1kRaster::begin_frame() {
    const u32 n = submitted_.load(std::memory_order_relaxed);
    if (n >= kLists - 1) wait_until(n - (kLists - 1)); // the list about to be reused is drawn
    spelunk::NativeList& list = lists_[n % kLists];
    list.Clear();
    return &list;
}

void Cv1kRaster::submit_frame() {
    submitted_.store(submitted_.load(std::memory_order_relaxed) + 1, std::memory_order_release);
}

void Cv1kRaster::wait_for_window(u32 x, u32 y) {
    const u32 submitted = submitted_.load(std::memory_order_relaxed);
    for (u32 n = submitted; n != drawn_.load(std::memory_order_acquire); --n) { // the newest list first
        if (touches(lists_[(n - 1) % kLists], x, y)) {
            wait_until(n);
            return;
        }
    }
}

void Cv1kRaster::sync() { wait_until(submitted_.load(std::memory_order_relaxed)); }

void Cv1kRaster::wait_until(u32 done) {
    Backoff backoff(50);
    while (static_cast<s32>(drawn_.load(std::memory_order_acquire) - done) < 0) backoff.pause();
}

bool Cv1kRaster::touches(const spelunk::NativeList& list, u32 x, u32 y) {
    // VRAM wraps round on both sides for the screen; what is drawn never does
    const auto meets = [](s32 first, s32 last, u32 from, u32 length, u32 size) {
        const s32 a = static_cast<s32>(from & (size - 1)), b = a + static_cast<s32>(length) - 1;
        const s32 s = static_cast<s32>(size);
        return (first <= b && last >= a) || (b >= s && first <= b - s);
    };
    const auto inside = [&](s32 x0, s32 y0, s32 x1, s32 y1) {
        using B = spelunk::Blitter;
        return meets(x0, x1, x, B::kScreenWidth, B::kVramWidth) && meets(y0, y1, y, B::kScreenHeight, B::kVramHeight);
    };
    for (const auto& d : list.draws) {
        if (inside(d.x0, d.y0, d.x1, d.y1)) return true;
    }
    for (const auto& u : list.uploads) {
        if (inside(u.x, u.y, u.x + u.width - 1, u.y + u.height - 1)) return true;
    }
    return false;
}

void Cv1kRaster::run() {
    PlatformThreads::pin_to_core(kDrawCore);
    Backoff backoff(1000);
    while (true) {
        const u32 n = drawn_.load(std::memory_order_relaxed);
        if (n == submitted_.load(std::memory_order_acquire)) {
            if (stop_.load(std::memory_order_acquire)) return;
            backoff.pause();
            continue;
        }
        spelunk::Blitter::Replay(lists_[n % kLists], vram_);
        drawn_.store(n + 1, std::memory_order_release);
        backoff = Backoff(1000);
    }
}

} // namespace cave
