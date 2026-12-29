// The menus: the game list, the pause menu, the settings and the controls. It takes the controller's state once a frame,
// says what the application has to do, and draws itself on a Canvas. It touches no file and no hardware.
#pragma once

#include "canvas.hpp"
#include "settings.hpp"
#include "strings.hpp"

#include <string>
#include <vector>

namespace cave {

struct GameItem {
    enum class Support : u8 { Yes, No, Unknown };
    std::string title, file, path;
    bool usb = false;
    Support support = Support::Yes;
};

enum class UiAction : u8 {
    None, Launch, Resume, Reset, ExitGame, SaveState, LoadState, ImportUsb, Rescan, CopyLogs,
    SettingsChanged
};

struct UiCommand {
    UiAction action = UiAction::None;
    std::size_t game = 0; // (Launch)
};

class AppUi {
public:
    enum class Screen : u8 { List, Pause, Settings, Controls };

    explicit AppUi(Settings& settings) : settings_(settings) {}

    bool spanish() const {
        return settings_.language == Language::Spanish || (settings_.language == Language::Auto && system_spanish_);
    }
    const char* str(Str s) const { return tr(spanish(), s); }
    void set_system_spanish(bool on) { system_spanish_ = on; }

    // Sorted: what can be played first, by name
    void set_games(std::vector<GameItem> games);
    const std::vector<GameItem>& games() const { return games_; }
    std::size_t selected() const { return selected_; }
    Screen screen() const { return screen_; }

    void show_list();
    // The menu over a game: `picture` is what it was showing
    void show_pause(const std::string& title, const u16* picture, u32 w, u32 h, Orientation orient);
    void set_has_state(bool on) { has_state_ = on; }
    void set_status(const std::string& text) { status_ = text; }

    UiCommand update(const PadState& pad);
    void draw(Canvas& c) const;
    // A box over whatever is drawn, for what takes a while
    static void draw_busy(Canvas& c, const std::string& text);

private:
    void open(Screen s);
    void move(int& row, int rows, u32 pressed) const;
    UiCommand update_list(u32 pressed);
    UiCommand update_pause(u32 pressed);
    UiCommand update_settings(u32 pressed);
    UiCommand update_controls(u32 pressed, u32 buttons);
    void draw_list(Canvas& c) const;
    void draw_pause(Canvas& c) const;
    void draw_settings(Canvas& c) const;
    void draw_controls(Canvas& c) const;
    void draw_header(Canvas& c, const std::string& title) const;
    std::string setting_value(int row) const;
    bool change_setting(int row, int step);

    Settings& settings_;
    bool system_spanish_ = false;
    std::vector<GameItem> games_;
    std::size_t selected_ = 0;
    Screen screen_ = Screen::List, back_ = Screen::List, controls_back_ = Screen::Settings;
    int pause_row_ = 0, settings_row_ = 0, controls_row_ = 0;
    int confirm_row_ = -1; // the pause menu's row waiting for a second press
    bool capturing_ = false, capture_armed_ = false, has_state_ = false;
    std::string status_, title_;
    Canvas backdrop_; // the paused game, dimmed
    u32 previous_ = ~0u, repeat_ = 0, live_ = 0;
};

} // namespace cave
