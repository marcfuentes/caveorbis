// The CV1000 blitter's pixels: eight at a time (third_party/spelunkomp/machine/blit_vector.h) against one at a time, for
// every blend mode with random draws, some of which read what they write; then the drawing thread against drawing in place.
#include "../src/core/video/cv1k_raster.hpp"
#include <cstdio>
#include <random>
#include <vector>

namespace {

using spelunk::Blitter;
using spelunk::NativeDraw;
using spelunk::NativeList;

NativeDraw random_draw(std::mt19937& rng, int mode, int area) {
    NativeDraw n{};
    const int w = 1 + static_cast<int>(rng() % 70), h = 1 + static_cast<int>(rng() % 12);
    n.x0 = static_cast<int>(rng() % area); n.y0 = static_cast<int>(rng() % 200);
    n.x1 = n.x0 + w - 1; n.y1 = n.y0 + h - 1;
    const bool flip_x = rng() & 1, flip_y = rng() & 1;
    const int sx = 80 + static_cast<int>(rng() % area), sy = static_cast<int>(rng() % 220); // source of (x0, y0)
    n.sx = flip_x ? sx + n.x0 : sx - n.x0;
    n.sy = flip_y ? sy + 12 + n.y0 : sy - n.y0;
    n.flags = mode | (rng() & 1 ? NativeDraw::kTinted : 0) | (rng() & 1 ? NativeDraw::kTransparent : 0) |
              (flip_x ? NativeDraw::kFlipX : 0) | (flip_y ? NativeDraw::kFlipY : 0);
    n.colours = static_cast<int>(rng() & 0x0FFFFFFF);
    return n;
}

} // namespace

int run_cv1k_blit_tests() {
    std::mt19937 rng(1000);
    constexpr std::size_t kSize = static_cast<std::size_t>(Blitter::kVramWidth) * Blitter::kVramHeight;
    std::vector<cave::u16> one(kSize, 0);
    for (std::size_t y = 0; y < 400; ++y) {
        for (std::size_t x = 0; x < 1200; ++x) one[y * Blitter::kVramWidth + x] = static_cast<cave::u16>(rng());
    }
    std::vector<cave::u16> eight = one, threaded = one;

    (void)Blitter(); // (its tables)
    {
        cave::Cv1kRaster raster(threaded.data());
        for (int round = 0; round < 260; ++round) {
            NativeList list;
            for (int i = 0; i < 60; ++i) list.draws.push_back(random_draw(rng, (round + i) % 65, i % 3 ? 900 : 60));
            list.steps.push_back({false, 0, 60});
            // an upload, then the first draws again over it
            list.uploads.push_back({300, 50, 33, 9, 0});
            for (int i = 0; i < 33 * 9; ++i) list.pixels.push_back(static_cast<cave::u16>(rng()));
            list.steps.push_back({true, 0, 1});
            list.steps.push_back({false, 0, 20});
            Blitter::vectorised = false;
            Blitter::Replay(list, one.data());
            Blitter::vectorised = true;
            Blitter::Replay(list, eight.data());
            if (one != eight && round % 20 == 19) {
                std::printf("FAIL test_cv1k_blit: eight at a time differs (round %d)\n", round);
                return 1;
            }
        }
    }
    if (one != eight) { std::printf("FAIL test_cv1k_blit: eight at a time differs\n"); return 1; }

    // The window shown after each list, waited for as the machine does
    cave::Cv1kRaster raster(threaded.data());
    std::vector<cave::u16> direct = threaded;
    for (int frame = 0; frame < 200; ++frame) {
        NativeList* noted = raster.begin_frame();
        for (int i = 0; i < 80; ++i) {
            NativeDraw n = random_draw(rng, i % 65, 200);
            if (frame % 2) { n.x0 += 400; n.x1 += 400; n.sx += n.flags & NativeDraw::kFlipX ? 400 : -400; } // (beside the other)
            noted->draws.push_back(n);
        }
        noted->steps.push_back({false, 0, 80});
        const NativeList copy = *noted;
        raster.submit_frame();
        const cave::u32 shown = frame % 3 ? (frame % 2 ? 0 : 400) : (frame % 2 ? 400 : 0);
        Blitter::Replay(copy, direct.data());
        raster.wait_for_window(shown, 0);
        for (std::size_t y = 0; y < Blitter::kScreenHeight; ++y) {
            const std::size_t at = y * Blitter::kVramWidth + shown;
            if (!std::equal(&direct[at], &direct[at] + Blitter::kScreenWidth, &threaded[at])) {
                std::printf("FAIL test_cv1k_blit: the picture of frame %d is not finished\n", frame);
                return 1;
            }
        }
    }
    raster.sync();
    if (direct != threaded) { std::printf("FAIL test_cv1k_blit: the drawing thread differs\n"); return 1; }
    std::printf("PASS test_cv1k_blit\n");
    return 0;
}
