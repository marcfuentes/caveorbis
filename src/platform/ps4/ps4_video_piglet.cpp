#include "ps4_video.hpp"

#if defined(CAVEORBIS_PLATFORM_PS4)
#include <orbis/libkernel.h>
#endif

namespace cave {

bool Ps4VideoPiglet::try_init() {
#if defined(CAVEORBIS_PLATFORM_PS4)
    const char* piglet_paths[] = {
        "/data/self/system/common/lib/libScePigletv2VSH.sprx",
        "/data/caveorbis/modules/libScePigletv2VSH.sprx"
    };
    const char* shacc_paths[] = {
        "/data/self/system/common/lib/libSceShaccVSH.sprx",
        "/data/caveorbis/modules/libSceShaccVSH.sprx"
    };

    int piglet_mod = -1;
    int shacc_mod = -1;
    for (const char* p : shacc_paths) {
        shacc_mod = sceKernelLoadStartModule(p, 0, nullptr, 0, nullptr, nullptr);
        if (shacc_mod >= 0) break;
    }
    for (const char* p : piglet_paths) {
        piglet_mod = sceKernelLoadStartModule(p, 0, nullptr, 0, nullptr, nullptr);
        if (piglet_mod >= 0) break;
    }

    available_ = (piglet_mod >= 0 && shacc_mod >= 0);
    return available_;
#else
    available_ = false;
    return false;
#endif
}

void Ps4VideoPiglet::present(const u16* fb_rgb555, u32 src_w, u32 src_h,
                             Orientation orient, bool integer_scale, bool scanlines) {
    (void)fb_rgb555; (void)src_w; (void)src_h;
    (void)orient; (void)integer_scale; (void)scanlines;
    // When Piglet SPRXs are loaded, upload GL_RGBA + GL_UNSIGNED_SHORT_5_5_5_1
    // and draw full-screen quad with shaders/present.vert & present.frag
}

void Ps4VideoPiglet::shutdown() {
    available_ = false;
}

} // namespace cave
