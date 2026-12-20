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

void Ps4VideoDirect::present(const u16* fb_rgb555, u32 src_w, u32 src_h,
                             Orientation orient, bool integer_scale, bool scanlines) {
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

    const u32 out_w = (orient == Orientation::Yoko) ? src_w : src_h;
    const u32 out_h = (orient == Orientation::Yoko) ? src_h : src_w;
    u32 scale = std::min(kScreenW / out_w, kScreenH / out_h);
    if (!integer_scale || scale == 0) scale = std::max(1u, scale);

    const u32 dst_w = out_w * scale;
    const u32 dst_h = out_h * scale;
    const u32 off_x = (kScreenW - dst_w) / 2;
    const u32 off_y = (kScreenH - dst_h) / 2;

    // Pre-convert one scanline into a cached stack buffer (avoids uncached WC_GARLIC read-modify-write)
    alignas(16) u32 line_cache[kScreenW];
    alignas(16) u32 scan_cache[kScreenW];

    for (u32 y = 0; y < out_h; ++y) {
        // Build scaled scanline in L1 cache
        for (u32 x = 0; x < out_w; ++x) {
            u32 sx_src = x;
            u32 sy_src = y;
            if (orient == Orientation::TateCW) {
                sx_src = y;
                sy_src = src_h - 1 - x;
            } else if (orient == Orientation::TateCCW) {
                sx_src = src_w - 1 - y;
                sy_src = x;
            }
            const u32 argb = rgb555_to_xrgb8888(fb_rgb555[sy_src * src_w + sx_src]);
            const u32 dark = ((argb >> 1) & 0x007F7F7Fu) | 0xFF000000u;
            u32* lp = line_cache + x * scale;
            u32* sp = scan_cache + x * scale;
            for (u32 sx = 0; sx < scale; ++sx) {
                lp[sx] = argb;
                sp[sx] = dark;
            }
        }

        // Stream sequential 128-bit non-temporal SSE4.2 stores (_mm_stream_si128) to WC_GARLIC framebuffer
        // to avoid polluting Jaguar L1 (32 KB) and L2 (2 MB) caches.
        for (u32 sy = 0; sy < scale; ++sy) {
            const bool darken = scanlines && (sy == scale - 1) && (scale >= 2);
            const u32* src_row = darken ? scan_cache : line_cache;
            u32* dst_row = dst + (off_y + y * scale + sy) * kScreenW + off_x;
            u32 x = 0;
            while (x < dst_w && (reinterpret_cast<std::uintptr_t>(dst_row + x) & 0xFu) != 0) {
                dst_row[x] = src_row[x];
                ++x;
            }
            for (; x + 4 <= dst_w; x += 4) {
                __m128i px = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src_row + x));
                _mm_stream_si128(reinterpret_cast<__m128i*>(dst_row + x), px);
            }
            for (; x < dst_w; ++x) {
                dst_row[x] = src_row[x];
            }
        }
    }
    _mm_sfence();

    sceVideoOutSubmitFlip(video_handle_, current_buf_, ORBIS_VIDEO_OUT_FLIP_VSYNC, flip_arg_++);
    current_buf_ = (current_buf_ + 1) % kNumBuffers;
#else
    (void)orient;
    (void)integer_scale;
    (void)scanlines;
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
