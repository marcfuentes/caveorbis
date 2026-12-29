#include "app_ui.hpp"

#include <algorithm>
#include <cctype>
#include <type_traits>

#ifndef CAVEORBIS_VERSION
#define CAVEORBIS_VERSION "dev"
#endif

namespace cave {

namespace {

constexpr u16 kBack = rgb(14, 16, 26), kBar = rgb(30, 34, 54), kRow = rgb(52, 62, 104), kText = rgb(232, 232, 240),
              kDim = rgb(136, 140, 164), kAccent = rgb(255, 196, 64), kBad = rgb(255, 112, 112);
constexpr int kRowH = 20, kTop = 52, kListRows = 12;
constexpr u32 kRepeatAfter = 24, kRepeatEvery = 5; // frames

enum SettingsRow { kLanguage, kRotation, kSize, kScanlines, kTiming, kAutoFire, kStick, kDeadZone, kControlsRow, kLogs, kSettingsRows };
enum PauseRow { kResume, kSave, kLoad, kReset, kControls, kSettings, kExit, kPauseRows };
constexpr int kControlRows = static_cast<int>(kActionCount) + 1; // the actions, then "restore defaults"

constexpr Str kActionNames[kActionCount] = {Str::Shot, Str::Bomb, Str::ButtonC, Str::AutoShot, Str::Coin, Str::Start, Str::QuickSave, Str::QuickLoad};
constexpr u32 kRates[] = {0, 10, 12, 15, 20, 30};
constexpr u32 kDeadZones[] = {15, 30, 45, 60};

void highlight(Canvas& c, int y, int width = Canvas::kWidth - 24) {
    c.fill(12, y, width, kRowH, kRow);
    c.fill(12, y, 4, kRowH, kAccent);
}

// Button pictures and what each does, along the bottom
struct Hint { u32 button; const char* label; };
void hints(Canvas& c, std::initializer_list<Hint> list) {
    c.fill(0, Canvas::kHeight - 28, Canvas::kWidth, 28, kBar);
    int x = 14;
    for (const Hint& h : list) {
        x += c.button(x, Canvas::kHeight - 22, h.button) + 5;
        c.text(x, Canvas::kHeight - 22, h.label, kText);
        x += Canvas::text_width(h.label) + 18;
    }
}

template <std::size_t N>
u32 next_of(const u32 (&values)[N], u32 now, int step) {
    std::size_t at = 0;
    while (at + 1 < N && values[at] < now) ++at;
    return values[(at + N + static_cast<std::size_t>(step + static_cast<int>(N))) % N];
}

} // namespace

void AppUi::set_games(std::vector<GameItem> games) {
    const std::string was = selected_ < games_.size() ? games_[selected_].path : std::string();
    games_ = std::move(games);
    std::stable_sort(games_.begin(), games_.end(), [](const GameItem& a, const GameItem& b) {
        const bool pa = a.support == GameItem::Support::Yes, pb = b.support == GameItem::Support::Yes;
        return pa != pb ? pa : a.title != b.title ? a.title < b.title : a.path < b.path;
    });
    selected_ = 0;
    for (std::size_t i = 0; i < games_.size(); ++i) {
        if (games_[i].path == was) selected_ = i;
    }
}

void AppUi::open(Screen s) {
    screen_ = s;
    confirm_row_ = -1;
    capturing_ = false;
}

void AppUi::show_list() {
    open(Screen::List);
    previous_ = ~0u; // what is held now does nothing until it is let go
}

void AppUi::show_pause(const std::string& title, const u16* picture, u32 w, u32 h, Orientation orient) {
    open(Screen::Pause);
    title_ = title;
    pause_row_ = kResume;
    status_.clear();
    previous_ = ~0u;
    // (the game as it stopped, beside the menu)
    backdrop_.clear(kBack);
    backdrop_.picture(picture, w, h, orient, 420, 50, 204, 272);
}

UiCommand AppUi::update(const PadState& pad) {
    // (the stick moves through the menus, but not where it is being tried out)
    const u32 held = pad.buttons | (screen_ == Screen::Controls ? 0u : stick_directions(pad.lx, pad.ly, 50));
    u32 pressed = held & ~previous_;
    previous_ = held;
    // (a direction held repeats)
    if ((held & pad::Directions) && !(pressed & pad::Directions)) {
        if (++repeat_ >= kRepeatAfter) {
            pressed |= held & pad::Directions;
            repeat_ -= kRepeatEvery;
        }
    } else {
        repeat_ = 0;
    }
    live_ = pad.buttons | (settings_.left_stick ? stick_directions(pad.lx, pad.ly, settings_.dead_zone) : 0u);

    switch (screen_) {
        case Screen::List: return update_list(pressed);
        case Screen::Pause: return update_pause(pressed);
        case Screen::Settings: return update_settings(pressed);
        case Screen::Controls: return update_controls(pressed, pad.buttons);
    }
    return {};
}

void AppUi::move(int& row, int rows, u32 pressed) const {
    if (pressed & pad::Up) row = (row + rows - 1) % rows;
    if (pressed & pad::Down) row = (row + 1) % rows;
}

UiCommand AppUi::update_list(u32 pressed) {
    const std::size_t n = games_.size();
    if (n) {
        if (pressed & pad::Up) selected_ = (selected_ + n - 1) % n;
        if (pressed & pad::Down) selected_ = (selected_ + 1) % n;
        if (pressed & pad::Left) selected_ = selected_ > kListRows ? selected_ - kListRows : 0;
        if (pressed & pad::Right) selected_ = std::min(n - 1, selected_ + kListRows);
        if (pressed & pad::Cross) {
            if (games_[selected_].support != GameItem::Support::No) return {UiAction::Launch, selected_};
            status_ = games_[selected_].title + ": " + str(Str::NotSupported);
        }
    }
    if (pressed & pad::Square) return {UiAction::ImportUsb};
    if (pressed & pad::Triangle) return {UiAction::Rescan};
    if (pressed & pad::Options) {
        back_ = Screen::List;
        settings_row_ = 0;
        open(Screen::Settings);
    }
    return {};
}

UiCommand AppUi::update_pause(u32 pressed) {
    if (pressed & (pad::Circle | pad::Touch)) return {UiAction::Resume};
    const int before = pause_row_;
    move(pause_row_, kPauseRows, pressed);
    if (pause_row_ != before) confirm_row_ = -1;
    if (!(pressed & pad::Cross)) return {};
    switch (pause_row_) {
        case kResume: return {UiAction::Resume};
        case kSave: return {UiAction::SaveState};
        case kLoad:
            if (has_state_) return {UiAction::LoadState};
            break;
        case kControls:
            back_ = Screen::Pause;
            controls_row_ = 0;
            controls_back_ = Screen::Pause;
            open(Screen::Controls);
            break;
        case kSettings:
            back_ = Screen::Pause;
            settings_row_ = 0;
            open(Screen::Settings);
            break;
        case kReset:
        case kExit:
            if (confirm_row_ == pause_row_) {
                confirm_row_ = -1;
                return {pause_row_ == kReset ? UiAction::Reset : UiAction::ExitGame};
            }
            confirm_row_ = pause_row_;
            break;
        default: break;
    }
    return {};
}

bool AppUi::change_setting(int row, int step) {
    Settings& s = settings_;
    const auto cycle = [step](auto& value, int count) {
        using T = std::remove_reference_t<decltype(value)>;
        value = static_cast<T>((static_cast<int>(value) + step + count) % count);
    };
    switch (row) {
        case kLanguage: cycle(s.language, 3); return true;
        case kRotation: cycle(s.rotation, 5); return true;
        case kSize: s.fill_height = !s.fill_height; return true;
        case kScanlines: s.scanlines = !s.scanlines; return true;
        case kTiming:
            // (fast, light, exact: the reverse of the values' order)
            s.timing = static_cast<SlowdownMode>((static_cast<int>(s.timing) - step + 3) % 3);
            return true;
        case kAutoFire: s.autofire_hz = next_of(kRates, s.autofire_hz, step); return true;
        case kStick: s.left_stick = !s.left_stick; return true;
        case kDeadZone: s.dead_zone = next_of(kDeadZones, s.dead_zone, step); return true;
        default: return false;
    }
}

UiCommand AppUi::update_settings(u32 pressed) {
    if (pressed & (pad::Circle | pad::Options)) {
        open(back_);
        return {};
    }
    move(settings_row_, kSettingsRows, pressed);
    if (settings_row_ == kControlsRow && (pressed & pad::Cross)) {
        controls_row_ = 0;
        controls_back_ = Screen::Settings;
        open(Screen::Controls);
        return {};
    }
    if (settings_row_ == kLogs && (pressed & pad::Cross)) return {UiAction::CopyLogs};
    const int step = (pressed & pad::Left) ? -1 : (pressed & (pad::Right | pad::Cross)) ? 1 : 0;
    if (step != 0 && change_setting(settings_row_, step)) return {UiAction::SettingsChanged};
    return {};
}

UiCommand AppUi::update_controls(u32 pressed, u32 buttons) {
    if (capturing_) {
        if (buttons & pad::Touch) {
            capturing_ = false;
        } else if (!capture_armed_) {
            capture_armed_ = (buttons & kAssignable) == 0; // (what opened it has been let go)
        } else if (const u32 b = buttons & kAssignable) {
            settings_.bindings.assign(static_cast<Action>(controls_row_), b & (~b + 1)); // (the lowest of them)
            capturing_ = false;
            return {UiAction::SettingsChanged};
        }
        return {};
    }
    if (pressed & pad::Circle) {
        open(controls_back_);
        return {};
    }
    move(controls_row_, kControlRows, pressed);
    if (pressed & pad::Cross) {
        if (controls_row_ == static_cast<int>(kActionCount)) {
            settings_.bindings = Bindings{};
            return {UiAction::SettingsChanged};
        }
        capturing_ = true;
        capture_armed_ = false;
    }
    return {};
}

void AppUi::draw_header(Canvas& c, const std::string& title) const {
    c.fill(0, 0, Canvas::kWidth, 40, kBar);
    c.text(14, 4, "CaveOrbis", kAccent, 2);
    c.text(14 + Canvas::text_width("CaveOrbis", 2) + 16, 12, Canvas::fit(title, 52), kText);
    const std::string version = CAVEORBIS_VERSION;
    c.text(Canvas::kWidth - 14 - Canvas::text_width(version), 12, version, kDim);
}

void AppUi::draw(Canvas& c) const {
    if (screen_ == Screen::Pause) c = backdrop_;
    else c.clear(kBack);
    switch (screen_) {
        case Screen::List: draw_list(c); break;
        case Screen::Pause: draw_pause(c); break;
        case Screen::Settings: draw_settings(c); break;
        case Screen::Controls: draw_controls(c); break;
    }
}

void AppUi::draw_list(Canvas& c) const {
    draw_header(c, str(Str::Games));
    if (games_.empty()) {
        c.text(32, 80, str(Str::NoGames), kAccent, 2);
        c.text(32, 130, str(Str::NoGames1), kText);
        c.text(32, 154, str(Str::NoGames2), kText);
        c.text(32, 178, str(Str::NoGames3), kText);
    } else {
        const std::size_t first = selected_ >= kListRows ? selected_ - kListRows + 1 : 0;
        for (std::size_t i = first; i < games_.size() && i < first + kListRows; ++i) {
            const GameItem& g = games_[i];
            const int y = kTop + static_cast<int>(i - first) * kRowH;
            if (i == selected_) highlight(c, y);
            const bool ok = g.support == GameItem::Support::Yes;
            c.text(26, y + 2, Canvas::fit(g.title, 46), ok ? kText : kDim);
            if (!ok) c.text(402, y + 2, str(g.support == GameItem::Support::No ? Str::NotSupported : Str::Unknown), kDim);
            c.text(590, y + 2, g.usb ? "USB" : "PS4", g.usb ? kAccent : kDim);
        }
        if (first > 0) c.text(Canvas::kWidth - 14, kTop, "\u00AB", kDim);
        if (first + kListRows < games_.size()) c.text(Canvas::kWidth - 14, kTop + (kListRows - 1) * kRowH, "\u00BB", kDim);
        const GameItem& g = games_[selected_];
        c.text(26, 296, Canvas::fit(g.path, 60), kDim);
        const std::string count = std::to_string(selected_ + 1) + " / " + std::to_string(games_.size());
        c.text(Canvas::kWidth - 14 - Canvas::text_width(count), 296, count, kDim);
    }
    c.text(26, 314, Canvas::fit(status_, 74), kBad);
    hints(c, {{pad::Cross, str(Str::Play)}, {pad::Square, str(Str::CopyUsb)}, {pad::Triangle, str(Str::Rescan)}, {pad::Options, str(Str::Settings)}});
}

void AppUi::draw_pause(Canvas& c) const {
    draw_header(c, title_);
    constexpr Str kRows[kPauseRows] = {Str::Resume, Str::SaveState, Str::LoadState, Str::ResetGame, Str::Controls, Str::Settings, Str::ExitGame};
    c.text(32, kTop, str(Str::Paused), kAccent, 2);
    for (int i = 0; i < kPauseRows; ++i) {
        const int y = kTop + 44 + i * 24;
        if (i == pause_row_) highlight(c, y, 396);
        const bool usable = i != kLoad || has_state_;
        std::string label = str(kRows[i]);
        c.text(32, y + 2, label, usable ? kText : kDim);
        const int after = 32 + Canvas::text_width(label) + 16;
        if (i == kLoad && !has_state_) c.text(after, y + 2, std::string("(") + str(Str::NothingSaved) + ")", kDim);
    }
    if (confirm_row_ >= 0) {
        std::string again = str(Str::PressAgain);
        again[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(again[0])));
        c.text(32, 304, again, kBad);
    } else {
        c.text(32, 304, Canvas::fit(status_, 48), kAccent);
    }
    hints(c, {{pad::Cross, str(Str::Select)}, {pad::Circle, str(Str::Resume)}});
}

std::string AppUi::setting_value(int row) const {
    const Settings& s = settings_;
    switch (row) {
        case kLanguage:
            return s.language == Language::Auto ? str(Str::Auto) : s.language == Language::Spanish ? "Español" : "English";
        case kRotation: {
            constexpr const char* kAngles[] = {"", "0\u00B0", "90\u00B0", "180\u00B0", "270\u00B0"};
            return s.rotation == Rotation::Auto ? str(Str::Auto) : kAngles[static_cast<int>(s.rotation)];
        }
        case kSize: return str(s.fill_height ? Str::SizeFill : Str::SizeSharp);
        case kScanlines: return str(s.scanlines ? Str::On : Str::Off);
        case kTiming:
            return str(s.timing == SlowdownMode::None ? Str::TimingFast : s.timing == SlowdownMode::Reduced ? Str::TimingLight : Str::TimingExact);
        case kAutoFire: return s.autofire_hz == 0 ? str(Str::Off) : std::to_string(s.autofire_hz) + " " + str(Str::PerSecond);
        case kStick: return str(s.left_stick ? Str::On : Str::Off);
        case kDeadZone: return std::to_string(s.dead_zone) + " %";
        default: return "";
    }
}

void AppUi::draw_settings(Canvas& c) const {
    draw_header(c, str(Str::Settings));
    constexpr Str kRows[kSettingsRows] = {Str::Language, Str::Rotation, Str::Size, Str::Scanlines, Str::Timing,
                                          Str::AutoFire, Str::Stick, Str::DeadZone, Str::Controls, Str::CopyLogs};
    for (int i = 0; i < kSettingsRows; ++i) {
        const int y = kTop + i * 23;
        if (i == settings_row_) highlight(c, y);
        c.text(26, y + 2, str(kRows[i]), kText);
        const std::string value = setting_value(i);
        if (!value.empty()) c.text(310, y + 2, i == settings_row_ ? "< " + value + " >" : "  " + value, i == settings_row_ ? kAccent : kDim);
    }
    c.text(26, 296, Canvas::fit(status_, 74), kAccent);
    hints(c, {{pad::Cross, str(Str::Change)}, {pad::Circle, str(Str::Back)}});
}

void AppUi::draw_controls(Canvas& c) const {
    draw_header(c, str(Str::Controls));
    for (int i = 0; i < kControlRows; ++i) {
        const int y = kTop + i * 23;
        if (i == controls_row_) highlight(c, y);
        if (i < static_cast<int>(kActionCount)) {
            c.text(26, y + 2, str(kActionNames[i]), kText);
            const u32 b = settings_.bindings.button[static_cast<std::size_t>(i)];
            if (b) c.button(360, y + 2, b);
            else c.text(360, y + 2, "-", kDim);
        } else {
            c.text(26, y + 2, str(Str::Defaults), kText);
        }
    }
    // What the pad reports, to see that the stick and the buttons work
    c.text(26, 266, str(Str::Held), kDim);
    int x = 26 + Canvas::text_width(str(Str::Held)) + 12;
    std::string dirs;
    if (live_ & pad::Up) dirs += spanish() ? "Arriba " : "Up ";
    if (live_ & pad::Down) dirs += spanish() ? "Abajo " : "Down ";
    if (live_ & pad::Left) dirs += spanish() ? "Izquierda " : "Left ";
    if (live_ & pad::Right) dirs += spanish() ? "Derecha " : "Right ";
    c.text(x, 266, dirs, kAccent);
    x += Canvas::text_width(dirs);
    for (u32 b = pad::Cross; b <= pad::Options; b <<= 1) {
        if (live_ & b) x += c.button(x, 266, b) + 6;
    }
    c.text(26, 296, str(Str::MenuHint), kDim);
    hints(c, {{pad::Cross, str(Str::Change)}, {pad::Circle, str(Str::Back)}});
    if (capturing_) {
        c.fill(100, 120, 440, 120, kBar);
        c.frame(100, 120, 440, 120, kAccent);
        c.text(124, 138, str(Str::PressButton), kText);
        c.text(124, 164, str(kActionNames[controls_row_]), kAccent, 2);
        c.text(124, 208, str(Str::TouchCancels), kDim);
    }
}

void AppUi::draw_busy(Canvas& c, const std::string& text) {
    const std::string line = Canvas::fit(text, 66);
    const int w = Canvas::text_width(line) + 48, x = (Canvas::kWidth - w) / 2;
    c.fill(x, 150, w, 56, kBar);
    c.frame(x, 150, w, 56, kAccent);
    c.text(x + 24, 170, line, kText);
}

} // namespace cave
