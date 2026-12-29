#include "ps4_video.hpp"
#include "../../core/common/types.hpp"
#include <cstring>
#include <algorithm>
#include <vector>

#if defined(CAVEORBIS_PLATFORM_PS4)
#include <orbis/VideoOut.h>
#include <orbis/libkernel.h>
#include <immintrin.h>
#endif

namespace cave {

bool Ps4VideoDirect::init() {
#if defined(CAVEORBIS_PLATFORM_PS4)
    video_handle_ = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, nullptr);
    if (video_handle_ < 0) return false;

    const std::size_t buf_size = static_cast<std::size_t>(kScreenW) * kScreenH * 4;
    constexpr std::size_t kAlign = 0x200000;
    const std::size_t raw_size = buf_size * kNumBuffers;
    const std::size_t total_size = (raw_size + kAlign - 1) / kAlign * kAlign;
    off_t phys_addr = 0;
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), total_size, kAlign,
                                      ORBIS_KERNEL_WC_GARLIC, &phys_addr) < 0) {
        return false;
    }
    void* base_ptr = nullptr;
    if (sceKernelMapDirectMemory(&base_ptr, total_size, 0x33,
                                 0, phys_addr, kAlign) < 0) {
        sceKernelReleaseDirectMemory(phys_addr, total_size);
        return false;
    }

    OrbisVideoOutBufferAttribute attr{};
    sceVideoOutSetBufferAttribute(&attr, 0x80000000u,
                                  ORBIS_VIDEO_OUT_TILING_MODE_LINEAR,
                                  ORBIS_VIDEO_OUT_ASPECT_RATIO_16_9, kScreenW, kScreenH, kScreenW);

    void* addrs[kNumBuffers];
    for (int i = 0; i < kNumBuffers; ++i) {
        buffers_[i] = static_cast<u32*>(base_ptr) + (i * kScreenW * kScreenH);
        std::memset(buffers_[i], 0, buf_size);
        addrs[i] = buffers_[i];
    }
    sceVideoOutRegisterBuffers(video_handle_, 0, addrs, kNumBuffers, &attr);
    sceVideoOutSetFlipRate(video_handle_, 0); // 60 Hz

    OrbisKernelEqueue eq = 0;
    if (sceKernelCreateEqueue(&eq, "CaveOrbisFlipEQ") == 0) {
        if (sceVideoOutAddFlipEvent(eq, video_handle_, nullptr) == 0) {
            flip_eq_ = static_cast<u64>(eq);
        } else {
            sceKernelDeleteEqueue(eq);
        }
    }
    return true;
#else
    return true;
#endif
}

void Ps4VideoDirect::present(const u16* fb_rgb555, u32 src_w, u32 src_h, Orientation orient, bool fill, bool scanlines,
                             const Canvas* overlay) {
    if (!fb_rgb555 || src_w == 0 || src_h == 0) return;

#if defined(CAVEORBIS_PLATFORM_PS4)
    // Wait until the target flip slot is no longer pending on display (equeue event, zero busy-wait)
    OrbisVideoOutFlipStatus status{};
    while (true) {
        sceVideoOutGetFlipStatus(video_handle_, &status);
        if (status.flipArg >= flip_arg_ - (kNumBuffers - 1)) break;
        if (flip_eq_) {
            OrbisKernelEvent ev{};
            int nev = 0;
            sceKernelWaitEqueue(static_cast<OrbisKernelEqueue>(flip_eq_), &ev, 1, &nev, nullptr);
        } else {
            sceKernelUsleep(100);
        }
    }

    u32* dst = buffers_[current_buf_];
    if (!dst) return;

    // Streaming (non-temporal) 128-bit stores into the write-combined framebuffer: it is never read back, and the
    // caches are left alone
    const auto copy_row = [dst](u32 y, u32 x0, const u32* src, u32 width) {
        u32* row = dst + static_cast<std::size_t>(y) * kScreenW + x0;
        u32 x = 0;
        while (x < width && (reinterpret_cast<std::uintptr_t>(row + x) & 0xFu) != 0) { row[x] = src[x]; ++x; }
        for (; x + 4 <= width; x += 4) {
            _mm_stream_si128(reinterpret_cast<__m128i*>(row + x), _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + x)));
        }
        for (; x < width; ++x) row[x] = src[x];
    };

    const bool turned = orient == Orientation::TateCW || orient == Orientation::TateCCW;
    const Placement where = place(turned ? src_h : src_w, turned ? src_w : src_h, fill);
    if (!(where == placed_[current_buf_])) {
        std::memset(dst, 0, static_cast<std::size_t>(kScreenW) * kScreenH * 4); // (what was drawn before, around it)
        placed_[current_buf_] = where;
        overlaid_[current_buf_] = false;
    }
    if (overlaid_[current_buf_]) { // (the corner where a message was)
        for (u32 y = kOverlayAt; y < kOverlayAt + overlay_height_; ++y) {
            std::memset(dst + static_cast<std::size_t>(y) * kScreenW + kOverlayAt, 0, overlay_width_ * 4);
        }
        overlaid_[current_buf_] = false;
    }
    compose(fb_rgb555, src_w, src_h, orient, fill, scanlines, copy_row);

    if (overlay) {
        const u32 w = static_cast<u32>(overlay->width()), h = static_cast<u32>(overlay->height());
        u32 line[kScreenW];
        overlay_width_ = std::min(w * 2, kScreenW - kOverlayAt);
        overlay_height_ = std::min(h * 2, kScreenH - kOverlayAt);
        for (u32 j = 0; j < overlay_height_; ++j) {
            const u16* from = overlay->pixels() + static_cast<std::size_t>(j / 2) * w;
            for (u32 i = 0; i < overlay_width_; ++i) line[i] = rgb555_to_xrgb8888(from[i / 2]);
            copy_row(kOverlayAt + j, kOverlayAt, line, overlay_width_);
        }
        overlaid_[current_buf_] = true;
    }
    _mm_sfence();

    sceVideoOutSubmitFlip(video_handle_, current_buf_, ORBIS_VIDEO_OUT_FLIP_VSYNC, flip_arg_++);
    current_buf_ = (current_buf_ + 1) % kNumBuffers;
#else
    (void)orient;
    (void)fill;
    (void)scanlines;
    (void)overlay;
#endif
}

void Ps4VideoDirect::shutdown() {
#if defined(CAVEORBIS_PLATFORM_PS4)
    if (flip_eq_) {
        sceKernelDeleteEqueue(static_cast<OrbisKernelEqueue>(flip_eq_));
        flip_eq_ = 0;
    }
    if (video_handle_ >= 0) {
        sceVideoOutClose(video_handle_);
        video_handle_ = -1;
    }
#endif
}

} // namespace cave
