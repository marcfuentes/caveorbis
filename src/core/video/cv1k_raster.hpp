// Draws the CV1000 blitter's lists on a second thread. The board model works out how long each list takes without
// looking at a pixel, so the thread that runs the CPU only notes what is to be drawn (spelunk::NativeList) and this
// one draws it, with the software blitter's own code.
//
// No frame of delay is added: the games draw each frame beside the picture on show, so the picture at a frame's end
// usually needs only the lists of the frames before. wait_for_window() waits for exactly the lists that write inside the
// window about to be shown, which gives the same picture as drawing everything in order.
#pragma once

#include "../common/types.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <thread>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wshadow"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#endif
#include "spelunkomp/machine/blitter.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace cave {

class Cv1kRaster {
public:
    // vram: the blitter's (kVramWidth x kVramHeight). It must stay where it is while this object lives, and only be
    // touched from outside after sync()
    explicit Cv1kRaster(u16* vram);
    ~Cv1kRaster();
    Cv1kRaster(const Cv1kRaster&) = delete;
    Cv1kRaster& operator=(const Cv1kRaster&) = delete;

    // The empty list the next frame's operations are to be noted in (waits if the thread is kLists - 1 frames behind)
    spelunk::NativeList* begin_frame();
    // Hands the list of begin_frame() to the thread
    void submit_frame();

    // Waits until nothing still to be drawn falls in the 320 x 240 window at (x, y) of VRAM
    void wait_for_window(u32 x, u32 y);
    // Waits until everything handed over is drawn
    void sync();

private:
    static constexpr u32 kLists = 4;
    static bool touches(const spelunk::NativeList& list, u32 x, u32 y);
    void wait_until(u32 done);
    void run();

    u16* vram_;
    std::array<spelunk::NativeList, kLists> lists_;
    // Lists handed over and drawn so far (list n is lists_[n % kLists]); each is written by one thread only
    alignas(64) std::atomic<u32> submitted_{0};
    alignas(64) std::atomic<u32> drawn_{0};
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

} // namespace cave
