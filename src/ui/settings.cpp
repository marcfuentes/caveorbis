#include "settings.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace cave {

namespace {
// (the order of Action)
constexpr const char* kActionKeys[kActionCount] = {"shot", "bomb", "button_c", "auto_shot", "coin", "start", "save_state", "load_state"};
} // namespace

std::string Settings::serialize() const {
    std::string s = "# CaveOrbis settings\n";
    const auto put = [&](const char* key, u32 v) { s += std::string(key) + "=" + std::to_string(v) + "\n"; };
    put("language", static_cast<u32>(language));
    put("rotation", static_cast<u32>(rotation));
    put("fill_height", fill_height);
    put("scanlines", scanlines);
    put("timing", static_cast<u32>(timing));
    put("autofire_hz", autofire_hz);
    put("left_stick", left_stick);
    put("dead_zone", dead_zone);
    for (std::size_t i = 0; i < kActionCount; ++i) put(kActionKeys[i], bindings.button[i]);
    return s;
}

void Settings::parse(const std::string& text) {
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const std::size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        char* stop = nullptr;
        const unsigned long v = std::strtoul(line.c_str() + eq + 1, &stop, 10);
        if (stop == line.c_str() + eq + 1) continue; // (not a number)
        const u32 n = static_cast<u32>(v);
        if (key == "language" && n <= 2) language = static_cast<Language>(n);
        else if (key == "rotation" && n <= 4) rotation = static_cast<Rotation>(n);
        else if (key == "fill_height") fill_height = n != 0;
        else if (key == "scanlines") scanlines = n != 0;
        else if (key == "timing" && n <= 2) timing = static_cast<SlowdownMode>(n);
        else if (key == "autofire_hz" && n <= 30) autofire_hz = n;
        else if (key == "left_stick") left_stick = n != 0;
        else if (key == "dead_zone" && n <= 90) dead_zone = n;
        else {
            for (std::size_t i = 0; i < kActionCount; ++i) {
                // (one button or none, and only one that can be assigned)
                if (key == kActionKeys[i] && (n & (n - 1)) == 0 && (n & ~kAssignable) == 0) bindings.button[i] = n;
            }
        }
    }
}

bool Settings::load(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string text(4096, '\0');
    text.resize(std::fread(text.data(), 1, text.size(), f));
    std::fclose(f);
    parse(text);
    return true;
}

bool Settings::save(const std::string& path) const {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const std::string text = serialize();
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    return std::fclose(f) == 0 && ok;
}

Orientation orientation_for(Rotation rotation, Orientation games_own) {
    switch (rotation) {
        case Rotation::Deg0: return Orientation::Yoko;
        case Rotation::Deg90: return Orientation::TateCW;
        case Rotation::Deg180: return Orientation::Yoko180;
        case Rotation::Deg270: return Orientation::TateCCW;
        default: return games_own;
    }
}

} // namespace cave
