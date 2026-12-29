#include "controls.hpp"

#include <algorithm>
#include <cstdlib>

namespace cave {

void Bindings::assign(Action a, u32 b) {
    const std::size_t at = static_cast<std::size_t>(a);
    for (std::size_t i = 0; i < kActionCount; ++i) {
        if (i != at && b != 0 && button[i] == b) button[i] = button[at];
    }
    button[at] = b;
}

u32 stick_directions(u8 x, u8 y, u32 dead_zone_percent) {
    const int dx = static_cast<int>(x) - 128, dy = static_cast<int>(y) - 128;
    const int dead = 127 * static_cast<int>(dead_zone_percent) / 100;
    if (dx * dx + dy * dy <= dead * dead) return 0;
    // (a direction counts from 22.5 degrees off the other axis: eight equal slices)
    const int ax = std::abs(dx), ay = std::abs(dy);
    u32 out = 0;
    if (ax * 1000 > ay * 414) out |= dx < 0 ? pad::Left : pad::Right;
    if (ay * 1000 > ax * 414) out |= dy < 0 ? pad::Up : pad::Down;
    return out;
}

u16 game_input(u32 held, const Bindings& bindings, u32 autofire_hz, u64 frame) {
    u32 dirs = held & pad::Directions;
    // (the D-pad and the stick can ask for opposite ways at once, which no arcade stick could)
    if ((dirs & (pad::Up | pad::Down)) == (pad::Up | pad::Down)) dirs &= ~(pad::Up | pad::Down);
    if ((dirs & (pad::Left | pad::Right)) == (pad::Left | pad::Right)) dirs &= ~(pad::Left | pad::Right);

    const auto on = [&](Action a) { return (held & bindings.of(a)) != 0; };
    u32 pressed = dirs; // (the first four bits are the same)
    if (on(Action::Shot)) pressed |= 1u << 4;
    if (on(Action::Bomb)) pressed |= 1u << 5;
    if (on(Action::ButtonC)) pressed |= 1u << 6;
    if (on(Action::AutoShot)) {
        const u64 period = autofire_hz ? std::max<u64>(2, (60 + autofire_hz / 2) / autofire_hz) : 0;
        if (period == 0 || (frame % period) < period / 2) pressed |= 1u << 4;
    }
    if (on(Action::Coin)) pressed |= 1u << 7;
    if (on(Action::Start)) pressed |= 1u << 8;
    return static_cast<u16>(~pressed);
}

} // namespace cave
