// What the player chooses, kept in a text file (key=value) between runs.
#pragma once

#include "controls.hpp"

#include <string>

namespace cave {

enum class Language : u8 { Auto, Spanish, English };
enum class Rotation : u8 { Auto, Deg0, Deg90, Deg180, Deg270 };

struct Settings {
    Language language = Language::Auto;
    Rotation rotation = Rotation::Auto;
    bool fill_height = false; // the picture stretched to the screen's height, not a whole number of times its size
    bool scanlines = true;
    // CV1000: the board's exact timing takes several times what one of the console's cores can do, so without it
    SlowdownMode timing = SlowdownMode::None;
    u32 autofire_hz = 15;     // 0: the button is just held
    bool left_stick = true;
    u32 dead_zone = 30;       // percent
    Bindings bindings;

    std::string serialize() const;
    // Takes what it understands of `text`; the rest keeps its value
    void parse(const std::string& text);
    bool load(const std::string& path);
    bool save(const std::string& path) const;
};

// How a game's picture is turned: what the player chose, or the game's own way
Orientation orientation_for(Rotation rotation, Orientation games_own);

} // namespace cave
