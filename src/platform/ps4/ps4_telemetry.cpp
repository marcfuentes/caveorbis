#include "../../core/common/profiler.hpp"
#include <cstdio>

namespace cave {

bool write_selftest_json(const char* path, const FrameTelemetry& t, bool jit_smoke_ok, bool tate_ok) {
    FILE* f = std::fopen(path, "w");
    if (!f) return false;
    const char* jit_str = (t.jit_mode == JitMode::DualMapWX) ? "W^X"
                        : (t.jit_mode == JitMode::DirectRWX) ? "RWX"
                                                             : "Interpreter";
    std::fprintf(f,
        "{\n"
        "  \"jit_mode\": \"%s\",\n"
        "  \"aot_active\": %s,\n"
        "  \"jit_smoke_ok\": %s,\n"
        "  \"tate_rotation_ok\": %s,\n"
        "  \"fps\": %.2f,\n"
        "  \"cpu_ms\": %.3f,\n"
        "  \"blitter_ms\": %.3f,\n"
        "  \"present_ms\": %.3f,\n"
        "  \"audio_underruns\": %u,\n"
        "  \"jit_blocks_compiled\": %u\n"
        "}\n",
        jit_str,
        t.aot_active ? "true" : "false",
        jit_smoke_ok ? "true" : "false",
        tate_ok ? "true" : "false",
        t.fps,
        t.cpu_ms,
        t.blitter_ms,
        t.present_ms,
        t.audio_underruns,
        t.jit_blocks_compiled
    );
    std::fclose(f);
    return true;
}

} // namespace cave
