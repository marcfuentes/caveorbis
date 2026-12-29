// The menus: the controller (stick, bindings, what a game is sent), the settings file, the screens and where the
// picture goes on the television.
#include "../src/ui/app_ui.hpp"
#include "../src/ui/compose.hpp"
#include <cstdio>
#include <vector>

namespace {

int g_failed = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::printf("FAIL test_ui: %s\n", what); ++g_failed; }
}

using namespace cave;

// A press and its release
UiCommand tap(AppUi& ui, u32 buttons) {
    PadState p;
    ui.update(p);
    p.buttons = buttons;
    const UiCommand c = ui.update(p);
    ui.update(PadState{});
    return c;
}

void controls() {
    check(stick_directions(128, 128, 30) == 0 && stick_directions(150, 110, 30) == 0, "the stick's dead zone");
    check(stick_directions(0, 128, 30) == pad::Left && stick_directions(128, 0, 30) == pad::Up, "stick left and up");
    check(stick_directions(255, 255, 30) == (pad::Right | pad::Down), "stick diagonal");
    check(stick_directions(255, 150, 30) == pad::Right, "stick a little off an axis is that axis");

    Bindings b;
    const auto bits = [&](u32 held, u64 frame = 0) { return static_cast<u16>(~game_input(held, b, 15, frame)); };
    check(bits(pad::Up | pad::Cross) == 0x11, "up and shot");
    check(bits(pad::Left | pad::Right) == 0, "opposite directions cancel");
    check(bits(pad::R2 | pad::Options) == 0x180, "coin and start");
    check(bits(pad::Square, 0) == 0x10 && bits(pad::Square, 2) == 0 && bits(pad::Square, 4) == 0x10, "auto-fire at 15 a second");
    check(static_cast<u16>(~game_input(pad::Square, b, 0, 2)) == 0x10, "auto-fire off holds the button");

    b.assign(Action::Bomb, pad::Cross); // was the shot's: they change places
    check(b.of(Action::Bomb) == pad::Cross && b.of(Action::Shot) == pad::Circle, "assigning a used button swaps");
    check(bits(pad::Cross) == 0x20, "the new button does the new action");
}

void settings_file() {
    Settings a;
    a.rotation = Rotation::Deg90; a.fill_height = true; a.scanlines = false; a.autofire_hz = 20; a.dead_zone = 45;
    a.language = Language::Spanish;
    a.bindings.assign(Action::Coin, pad::L2);
    Settings b;
    b.parse(a.serialize());
    check(a.serialize() == b.serialize(), "settings written and read back");
    Settings c;
    c.parse("rotation=9\nshot=3\nbomb=abc\nnonsense\ncoin=65536\n");
    check(c.serialize() == Settings{}.serialize(), "a bad file changes nothing");
}

void screens() {
    Settings s;
    AppUi ui(s);
    std::vector<GameItem> games(3);
    games[0] = {"Zeta", "z.zip", "/z.zip", false, GameItem::Support::Yes};
    games[1] = {"Alfa", "a.zip", "/a.zip", true, GameItem::Support::No};
    games[2] = {"Beta", "b.zip", "/b.zip", false, GameItem::Support::Yes};
    ui.set_games(games);
    check(ui.games()[0].title == "Beta" && ui.games()[2].title == "Alfa", "playable games first, by name");

    ui.show_list();
    PadState held;
    held.buttons = pad::Cross;
    check(ui.update(held).action == UiAction::None, "a button held on arrival does nothing");
    check(tap(ui, pad::Down).action == UiAction::None && ui.selected() == 1, "down moves");
    UiCommand c = tap(ui, pad::Cross);
    check(c.action == UiAction::Launch && ui.games()[c.game].title == "Zeta", "cross launches the selected game");
    tap(ui, pad::Down);
    check(tap(ui, pad::Cross).action == UiAction::None, "an unsupported game is not launched");

    PadState stick;
    stick.ly = 255;
    const std::size_t at = ui.selected();
    ui.update(PadState{});
    ui.update(stick);
    check(ui.selected() != at, "the stick moves in the menus");

    std::vector<u16> frame(320 * 240, 0x1234);
    ui.show_pause("Game", frame.data(), 320, 240, Orientation::TateCCW);
    check(tap(ui, pad::Cross).action == UiAction::Resume, "the pause menu opens on resume");
    for (int i = 0; i < 6; ++i) tap(ui, pad::Down); // exit
    check(tap(ui, pad::Cross).action == UiAction::None, "leaving asks twice");
    check(tap(ui, pad::Cross).action == UiAction::ExitGame, "the second press leaves");

    // Reassigning a button: pause -> controls -> the shot's row
    ui.show_pause("Game", frame.data(), 320, 240, Orientation::TateCCW);
    for (int i = 0; i < 4; ++i) tap(ui, pad::Down);
    tap(ui, pad::Cross);
    check(ui.screen() == AppUi::Screen::Controls, "the controls open from the pause menu");
    tap(ui, pad::Cross);
    ui.update(PadState{});
    PadState press;
    press.buttons = pad::L2;
    check(ui.update(press).action == UiAction::SettingsChanged && s.bindings.of(Action::Shot) == pad::L2, "the next button is assigned");
    ui.update(PadState{});
    tap(ui, pad::Circle);
    check(ui.screen() == AppUi::Screen::Pause, "back returns to the pause menu");
    check(tap(ui, pad::Circle).action == UiAction::Resume, "circle resumes");

    ui.show_list();
    tap(ui, pad::Options);
    check(ui.screen() == AppUi::Screen::Settings, "options opens the settings");
    tap(ui, pad::Down);
    check(tap(ui, pad::Right).action == UiAction::SettingsChanged && s.rotation == Rotation::Deg0, "right changes a setting");
    tap(ui, pad::Left);
    check(s.rotation == Rotation::Auto, "left changes it back");
    tap(ui, pad::Circle);
    check(ui.screen() == AppUi::Screen::List, "back returns to the list");
}

void placement() {
    check(place(240, 320, false) == Placement{600, 60, 720, 960}, "a vertical game at whole pixels");
    check(place(240, 320, true) == Placement{555, 0, 810, 1080}, "a vertical game filling the height");
    check(place(640, 360, false) == Placement{0, 0, 1920, 1080}, "the menu fills the screen");

    // A 4 x 2 source with its corners marked: where the first screen pixel comes from in each orientation
    const u16 src[8] = {1, 0, 0, 2, 3, 0, 0, 4};
    const auto top_left = [&](Orientation o) {
        u32 first = 0;
        compose(src, 4, 2, o, false, false, [&](u32 y, u32, const u32* line, u32) {
            if (!first) { first = line[0]; (void)y; }
        });
        return first;
    };
    check(top_left(Orientation::Yoko) == rgb555_to_xrgb8888(1), "not turned");
    check(top_left(Orientation::TateCW) == rgb555_to_xrgb8888(3), "turned clockwise");
    check(top_left(Orientation::TateCCW) == rgb555_to_xrgb8888(2), "turned anticlockwise");
    check(top_left(Orientation::Yoko180) == rgb555_to_xrgb8888(4), "upside down");
}

} // namespace

int run_ui_tests() {
    g_failed = 0;
    controls();
    settings_file();
    screens();
    placement();
    if (!g_failed) std::printf("PASS test_ui\n");
    return g_failed ? 1 : 0;
}
