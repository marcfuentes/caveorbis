// The controller: what is held, the eight actions a player can put on any button, and the word the machines read.
#pragma once

#include "../core/common/types.hpp"

#include <array>

namespace cave {

// Physical controls, as the platform reports them
namespace pad {
enum : u32 {
    Up = 1u << 0, Down = 1u << 1, Left = 1u << 2, Right = 1u << 3,
    Cross = 1u << 4, Circle = 1u << 5, Square = 1u << 6, Triangle = 1u << 7,
    L1 = 1u << 8, R1 = 1u << 9, L2 = 1u << 10, R2 = 1u << 11, L3 = 1u << 12, R3 = 1u << 13,
    Options = 1u << 14, Touch = 1u << 15,
};
constexpr u32 Directions = Up | Down | Left | Right;
} // namespace pad

struct PadState {
    u32 buttons = 0;
    u8 lx = 128, ly = 128; // left stick, 0-255 with the middle at 128
    bool connected = true;
};

enum class Action : u8 { Shot, Bomb, ButtonC, AutoShot, Coin, Start, SaveState, LoadState, Count };
constexpr std::size_t kActionCount = static_cast<std::size_t>(Action::Count);

struct Bindings {
    // One button for each action (0: none)
    std::array<u32, kActionCount> button{pad::Cross, pad::Circle, pad::Triangle, pad::Square,
                                         pad::R2,    pad::Options, pad::L1,      pad::R1};

    u32 of(Action a) const { return button[static_cast<std::size_t>(a)]; }
    // Puts `b` on `a`. An action that had `b` takes what `a` had, so no button does two things
    void assign(Action a, u32 b);
};

// The directions the stick points at (8 ways), 0 inside the dead zone (in percent of the stick's travel)
u32 stick_directions(u8 x, u8 y, u32 dead_zone_percent);

// The buttons that can be put on an action (not the directions, not the touch pad: it opens the menu)
constexpr u32 kAssignable = pad::Cross | pad::Circle | pad::Square | pad::Triangle | pad::L1 | pad::R1 | pad::L2 | pad::R2 |
                            pad::L3 | pad::R3 | pad::Options;

// The menu: the touch pad, or both sticks pressed
inline bool menu_held(u32 buttons) { return (buttons & pad::Touch) != 0 || (buttons & (pad::L3 | pad::R3)) == (pad::L3 | pad::R3); }

// The word MachineInterface::run_frame takes (active low): bits 0-3 up down left right, 4-6 buttons A B C, 7 coin, 8 start.
// `held` is the buttons with the stick's directions added
u16 game_input(u32 held, const Bindings& bindings, u32 autofire_hz, u64 frame);

} // namespace cave
