#include "ps4_io.hpp"
#include <cmath>

#if defined(CAVEORBIS_PLATFORM_PS4)
#include <orbis/AudioOut.h>
#include <orbis/UserService.h>
#endif

namespace cave {

bool Ps4Audio::init() {
#if defined(CAVEORBIS_PLATFORM_PS4)
    sceAudioOutInit();
    handle_ = sceAudioOutOpen(ORBIS_USER_SERVICE_USER_ID_SYSTEM,
                              ORBIS_AUDIO_OUT_PORT_TYPE_MAIN,
                              0, kGrainSize, kSampleRate,
                              ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
    return handle_ >= 0;
#else
    return true;
#endif
}

void Ps4Audio::submit(const s16* stereo_pcm) {
#if defined(CAVEORBIS_PLATFORM_PS4)
    if (handle_ >= 0 && stereo_pcm) {
        if (sceAudioOutOutput(handle_, stereo_pcm) < 0) {
            underruns_++;
        }
    }
#else
    (void)stereo_pcm;
#endif
}

void Ps4Audio::generate_test_tone_440hz(s16* out_stereo, std::size_t frames, double& phase) {
    constexpr double kStep = 2.0 * 3.14159265358979323846 * 440.0 / kSampleRate;
    for (std::size_t i = 0; i < frames; ++i) {
        const s16 s = static_cast<s16>(std::sin(phase) * 4000.0);
        out_stereo[i * 2 + 0] = s;
        out_stereo[i * 2 + 1] = s;
        phase += kStep;
    }
}

void Ps4Audio::shutdown() {
#if defined(CAVEORBIS_PLATFORM_PS4)
    if (handle_ >= 0) {
        sceAudioOutClose(handle_);
        handle_ = -1;
    }
#endif
}

} // namespace cave
