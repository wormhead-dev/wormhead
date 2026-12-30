// SPDX-License-Identifier: GPL-3.0-or-later
#include <app_access.hh>
#include <app_sound.hh>
#include <online/game_schemes.hh>
#include <overlays/toast.hh>
#include <pages/reset_step.hh>
#include <screens/loading_screen.hh>
#include <screens/match_screen.hh>
#include <screens/menu_screen.hh>
#include <screens/screen.hh>

#include <wh/app/app.hh>
#include <wh/app/settings.hh>
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/audio/frontend/button_sounds.hh>
#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/trigger.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/events/control.hh>
#include <wh/controls/events/gamepad_axis.hh>
#include <wh/controls/events/gamepad_button.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/maps/saved_maps.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/game_input.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_loading.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/schemes/user_schemes.hh>
#include <wh/game/teams/random_names.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/ids/sound_ids.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/menu/menu_page.hh>
#include <wh/network/endpoint.hh>
#include <wh/protocol/lan/discovery.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/rmlui/page_layer.hh>
#include <wh/sdl/audio.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/screens/screens.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sound/match_sound.hh>
#include <wh/sound/menu_sound.hh>
#include <wh/sound/sound_rate.hh>
#include <wh/utils/utf8.hh>
#include <wh/wormnet/game_list.hh>
#include <wh/wormnet/hosted_game.hh>
#include <wh/wormnet/lobby/hosted_lobby.hh>
#include <wh/wormnet/lobby/joined_lobby.hh>
#include <wh/wormnet/lobby/lobby_round.hh>

#include <support/builtin_schemes_program.hh>
#include <support/captured_logs.hh>
#include <support/disk_audio.hh>
#include <support/fake_lan_host.hh>
#include <support/fake_wormnat.hh>
#include <support/fake_wormnet.hh>
#include <support/game_program.hh>
#include <support/installed_schemes.hh>
#include <support/level_archive_builder.hh>
#include <support/lobby_player.hh>
#include <support/looked_up.hh>
#include <support/loopback_ports.hh>
#include <support/match_access.hh>
#include <support/match_sound_files.hh>
#include <support/menu_sound_files.hh>
#include <support/paletted_bmp.hh>
#include <support/shown_words.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>
#include <support/temp_folder.hh>
#include <support/virtual_gamepad.hh>
#include <support/waiting.hh>
#include <support/wave_files.hh>
#include <support/weapon_icons_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <future>
#include <initializer_list>
#include <ios>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#ifndef WH_PROTOCOL_DATASET_DIR
#error "WH_PROTOCOL_DATASET_DIR must name the repository's recordings"
#endif

using wh::app::App;
using wh::app::LoadingScreen;
using wh::app::MatchScreen;
using wh::app::MenuScreen;
using wh::app::Porthole;
using wh::app::ResetStep;
using wh::app::Settings;
using wh::app::test::AppAccess;
using wh::rmlui::test::shown_cursor;
using wh::rmlui::test::shown_words;
using Volume = Settings::Sound::Volume;
using wh::assets::SchemeOption;
using wh::audio::frontend::ButtonSound;
using wh::controls::GamepadAxis;
using wh::controls::GamepadButton;
using wh::controls::Key;
using wh::controls::MouseButton;
using wh::game::DrawBackend;
using wh::game::FrameClock;
using wh::game::LightingLevel;
using wh::game::test::MatchAccess;
using wh::match_setup::QuickOption;
using wh::match_setup::SchemeRule;
using wh::match_setup::StepEnds;
using wh::match_setup::StepWay;
using wh::menu::MenuPage;
using wh::sdl::audio_driver;
using wh::sdl::gpu_available;
using wh::sdl::gpu_drivers;
using wh::sdl::screen_names;
using wh::sdl::video_driver;
using wh::sdl::Visibility;
using wh::test::button_level_at;
using wh::test::DiskAudio;
using wh::test::Heard;
using wh::test::heard_in;
using wh::test::LobbyPlayer;
using wh::test::music_level_at;
using wh::test::VirtualGamepad;
using wh::test::write_button_sounds;
using wh::test::write_menu_music;
using wh::testing::TempFolder;

namespace {

constexpr std::uint64_t TIME_LATER_MS = 1000;

// A moment of the app's, in nanoseconds, and a second as long.
constexpr std::uint64_t SOME_TIME_NS = 7'000'000'000;
constexpr std::uint64_t A_SECOND_NS = 1'000'000'000;

// The app in a hidden window, on the settings' game folder, or on the
// run's when there is one.
App hidden_app(const Settings& settings = {}, const std::optional<std::filesystem::path>& game_folder = {},
               const std::optional<wh::app::FirstRun>& first_run = std::nullopt) {
    auto app = App::create({.settings = settings,
                            .game_folder = game_folder.value_or(settings.game.folder),
                            .visibility = Visibility::HIDDEN,
                            .first_run = first_run});
    if (!app) {
        FAIL(app.error());
    }

    return std::move(app).value();
}

void push(SDL_EventType type) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(type);
    REQUIRE(SDL_PushEvent(&event));
}

void push_resized(int width, int height) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(SDL_EVENT_WINDOW_RESIZED);
    event.window.data1 = width;
    event.window.data2 = height;
    REQUIRE(SDL_PushEvent(&event));
}

// What the window sends as it goes `type`, which a hidden window doesn't.
void push_window_event(SDL_EventType type) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(type);
    REQUIRE(SDL_PushEvent(&event));
}

void push_key_a(bool down) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP);
    event.key.scancode = SDL_SCANCODE_A;
    event.key.key = SDLK_A;
    event.key.down = down;
    REQUIRE(SDL_PushEvent(&event));
}

void push_key(SDL_Scancode scancode, SDL_Keycode keycode, bool down, bool repeat = false) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP);
    event.key.scancode = scancode;
    event.key.key = keycode;
    event.key.down = down;
    event.key.repeat = repeat;
    REQUIRE(SDL_PushEvent(&event));
}

void push_button(bool down) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP);
    event.button.button = SDL_BUTTON_LEFT;
    event.button.down = down;
    // Off the window's corner, where RmlUi finds the elements it never laid out.
    event.button.x = 10.0F;
    event.button.y = 10.0F;
    REQUIRE(SDL_PushEvent(&event));
}

// A press and a release of the left button at `x`, `y` in the window.
void push_click(float x, float y) {
    for (const bool down : {true, false}) {
        SDL_Event event{};
        event.type = static_cast<Uint32>(down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP);
        event.button.button = SDL_BUTTON_LEFT;
        event.button.down = down;
        event.button.x = x;
        event.button.y = y;
        REQUIRE(SDL_PushEvent(&event));
    }
}

void push_motion(float dx, float dy) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(SDL_EVENT_MOUSE_MOTION);
    event.motion.xrel = dx;
    event.motion.yrel = dy;
    REQUIRE(SDL_PushEvent(&event));
}

void push_wheel(Sint32 notches_y) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(SDL_EVENT_MOUSE_WHEEL);
    event.wheel.y = static_cast<float>(notches_y);
    event.wheel.integer_y = notches_y;
    REQUIRE(SDL_PushEvent(&event));
}

// SDL holds a gamepad's events back from an app with windows and no focus, as
// the tests' hidden windows are; this lets them through while it lives.
class GamepadsInBackground {
public:
    GamepadsInBackground() { SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); }

    GamepadsInBackground(const GamepadsInBackground&) = delete;
    GamepadsInBackground& operator=(const GamepadsInBackground&) = delete;
    GamepadsInBackground(GamepadsInBackground&&) = delete;
    GamepadsInBackground& operator=(GamepadsInBackground&&) = delete;

    ~GamepadsInBackground() { SDL_ResetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS); }
};

// A press and a release of the key.
void press(SDL_Scancode scancode, SDL_Keycode keycode) {
    push_key(scancode, keycode, true);
    push_key(scancode, keycode, false);
}

// A game folder the test writes, with one of the repository's recordings in
// its User\\Games, named as WA names one, and after it a file that isn't a
// recording.
struct GameWithRecordings {
    GameWithRecordings() {
        wh::testing::install_match_files(game);
        const std::filesystem::path games = game.folder().root() / "User" / "Games";
        std::filesystem::create_directories(games);
        std::filesystem::copy_file(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", recording());
        std::ofstream(games / "broken.WAgame") << "not a recording";
    }

    [[nodiscard]] std::filesystem::path recording() const {
        return game.folder().root() / "User" / "Games" / "2026-07-03 22.34.53 [Offline] 2-UP, 3-UP.WAgame";
    }

    [[nodiscard]] Settings settings() const {
        Settings settings;
        settings.game.folder = game.folder().root();
        return settings;
    }

    wh::match_setup::test::SyntheticGame game;
};

// The game's folder with saved teams by `names`, in order, each with worms
// named "Worm 1" and on.
void save_teams(const GameWithRecordings& game, std::initializer_list<std::string_view> names) {
    wh::assets::TeamFile file;
    for (const std::string_view name : names) {
        wh::assets::Team team;
        team.name = wh::assets::make_team_name(name);
        for (std::size_t worm = 0; worm < wh::assets::TEAM_WORM_COUNT; ++worm) {
            team.worm_names.at(worm) = wh::assets::make_team_name(std::format("Worm {}", worm + 1));
        }

        file.teams.push_back(team);
    }

    const std::vector<std::uint8_t> bytes = wh::assets::write_team_file(file).value();
    const std::filesystem::path teams = game.game.folder().root() / "User" / "Teams";
    std::filesystem::create_directories(teams);
    std::ofstream(teams / "WG.WGT", std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// The app on its Replays page, laid out with its list.
App on_replays(const Settings& settings) {
    App app = hidden_app(settings);
    press(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    return app;
}

// `settings` with WA's loading screen chosen, for the cases that read it.
Settings with_wa_loading_screen(Settings settings) {
    settings.window.modern_loading = false;
    return settings;
}

// Whether the spinner of the modern way into a match shows, as the last
// frame laid the pages out.
bool spinner_shown(const App& app) {
    return shown_words(AppAccess::ui(app), "loading-spinner", "loading-spinner").has_value();
}

// Whether a picture read back, four bytes a pixel, is all one colour.
bool one_colour(const std::vector<std::uint8_t>& picture) {
    constexpr std::size_t CHANNELS = 4;
    constexpr std::size_t COLOUR = 3;
    const std::span<const std::uint8_t> pixels(picture);
    for (std::size_t at = CHANNELS; at + CHANNELS <= pixels.size(); at += CHANNELS) {
        if (!std::ranges::equal(pixels.subspan(at, COLOUR), pixels.first(COLOUR))) {
            return false;
        }
    }

    return true;
}

// Whether two pictures read back are the same but for a GPU's own rounding,
// as a whole: a check that fails prints no picture's bytes.
bool near_picture(const std::vector<std::uint8_t>& picture, const std::vector<std::uint8_t>& other) {
    constexpr int ROUNDING = 2;
    return std::ranges::equal(picture, other, [](std::uint8_t byte, std::uint8_t other_byte) {
        return std::abs(static_cast<int>(byte) - static_cast<int>(other_byte)) <= ROUNDING;
    });
}

// Enter pressed, and held through `repeats` of its repeats.
void hold_enter(int repeats) {
    push_key(SDL_SCANCODE_RETURN, SDLK_RETURN, true);
    for (int repeat = 0; repeat < repeats; ++repeat) {
        push_key(SDL_SCANCODE_RETURN, SDLK_RETURN, true, true);
    }
}

// How many messages of the logs start with `start`.
std::size_t logged(const wh::testing::CapturedLogs& logs, std::string_view start) {
    return static_cast<std::size_t>(std::ranges::count_if(
        logs.logged(), [start](const wh::testing::Logged& entry) { return entry.text.starts_with(start); }));
}

// How many warnings of the logs mention `text`.
std::size_t warned_with(const wh::testing::CapturedLogs& logs, std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(logs.warnings(), [text](const wh::testing::Logged& entry) {
        return entry.text.find(text) != std::string::npos;
    }));
}

// Whether the Replays card shows the lit row's map once its read finishes,
// as the frames go on.
bool map_shown(App& app, const wh::testing::CapturedLogs& logs) {
    constexpr int MOST_FRAMES = 30'000;
    std::uint64_t now_ms = 0;
    for (int frame = 0; frame < MOST_FRAMES && logged(logs, "the Replays card ") == 0; ++frame) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        app.advance(now_ms += 1);
    }

    return logged(logs, "the Replays card shows the lit recording's map") == 1;
}

void push_text(const char* text) {
    SDL_Event event{};
    event.type = static_cast<Uint32>(SDL_EVENT_TEXT_INPUT);
    event.text.text = text;
    REQUIRE(SDL_PushEvent(&event));
}

const MenuScreen& menu_of(const App& app) { return std::get<MenuScreen>(AppAccess::screen(app)); }

// From the Game page to Match setup: Local Game is lit first.
void to_match_setup(App& app) {
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(menu_of(app).page() == MenuPage::MATCH_SETUP);
    REQUIRE(app.draw().has_value());
}

// On Match setup, the game folder's two saved teams added (save_teams): E
// goes to the Teams window's Add a team, and Enter there adds the lit saved
// team, whose row is lit then; Down from it is Add a team again.
void add_two_teams(App& app) {
    for (const auto& [to_add, key] : {std::pair(SDL_SCANCODE_E, SDLK_E), std::pair(SDL_SCANCODE_DOWN, SDLK_DOWN)}) {
        REQUIRE(app.draw().has_value());
        press(to_add, key);
        press(SDL_SCANCODE_RETURN, SDLK_RETURN);
        app.handle_events();
        REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
        REQUIRE(app.draw().has_value());
        if (to_add == SDL_SCANCODE_DOWN) {
            press(SDL_SCANCODE_DOWN, SDLK_DOWN);
        }

        press(SDL_SCANCODE_RETURN, SDLK_RETURN);
        app.handle_events();
        REQUIRE(menu_of(app).page() == MenuPage::MATCH_SETUP);
    }

    REQUIRE(menu_of(app).choices().teams.teams().size() == 2);
    REQUIRE(app.draw().has_value());
}

// F5 on Match setup with its teams: a match this machine plays.
const wh::game::Match& start_match(App& app) {
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    const wh::game::Match& match = std::get<MatchScreen>(AppAccess::screen(app)).match();
    REQUIRE(match.live());
    return match;
}

// Every window of the app's restored, should the Escape menu's Minimise have
// minimised one. A hidden window, as the tests' are, keeps the minimise for
// when it shows and says it is minimised meanwhile (a video driver that can't
// minimise keeps nothing), and a match on a minimised window takes no input.
void restore_windows() {
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    REQUIRE(windows != nullptr);
    for (SDL_Window* window : std::span(windows, static_cast<std::size_t>(count))) {
        if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) {
            CHECK(SDL_RestoreWindow(window));
        }
    }

    SDL_free(static_cast<void*>(windows));
}

// Every window of the app's minimised, until restore_windows: whether the video
// driver can.
[[nodiscard]] bool minimise_windows() {
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    REQUIRE(windows != nullptr);
    const bool all = std::ranges::all_of(std::span(windows, static_cast<std::size_t>(count)), [](SDL_Window* window) {
        return SDL_MinimizeWindow(window) && (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0;
    });
    SDL_free(static_cast<void*>(windows));
    return all;
}

// A match this machine plays on the app's screen left through the game's
// Escape menu, a frame at a time from `now_ms` of the app's time: `open`
// presses (true) and lets go (false) of the player's pause menu control. The
// pointer goes up past the menu's lines and comes down a step a frame,
// pressing, and each choice that asks to be confirmed gets "Yes", where the
// confirmation opens pointing: Sudden Death plays on, and the menu opens
// again; Draw or Quit ends the round, and with it the match.
void leave_through_menu(App& app, std::uint64_t now_ms, const std::function<void(bool)>& open) {
    constexpr float PAST_THE_TOP = -1000.0F;
    constexpr float STEP = 2.0F;
    // Far more steps than the menu is tall, and frames than a round's end
    // takes.
    constexpr int MOST_STEPS = 500;
    constexpr int MOST_FRAMES = 2000;
    std::uint64_t now = now_ms;
    const auto frame = [&] {
        app.handle_events();
        app.advance(now);
        app.handle_events();
        now += FrameClock::FRAME_MS;
    };
    const auto shown = [&] {
        const auto* screen = std::get_if<MatchScreen>(&AppAccess::screen(app));
        return screen == nullptr ? wh::game::EscapeMenuShown::NONE : screen->match().escape_menu();
    };
    const auto in_match = [&] { return std::holds_alternative<MatchScreen>(AppAccess::screen(app)); };
    const auto open_menu = [&] {
        open(true);
        frame();
        open(false);
        frame();
    };
    const auto click = [&](float dy) {
        push_motion(0.0F, dy);
        push_button(true);
        frame();
        push_button(false);
        frame();
        restore_windows();
    };

    open_menu();
    REQUIRE(shown() == wh::game::EscapeMenuShown::MENU);
    push_motion(0.0F, PAST_THE_TOP);
    frame();
    for (int step = 0; step < MOST_STEPS && in_match() && !std::get<MatchScreen>(AppAccess::screen(app)).match().end();
         ++step) {
        if (shown() == wh::game::EscapeMenuShown::NONE) {
            // Refused once Draw or Quit is ending the round.
            open_menu();
            if (shown() == wh::game::EscapeMenuShown::NONE) {
                break;
            }
        }

        click(STEP);
        if (shown() == wh::game::EscapeMenuShown::CONFIRMATION) {
            click(0.0F);
        }
    }

    for (int frames = 0; frames < MOST_FRAMES && in_match(); ++frames) {
        frame();
    }
}

// The same, the menu opened with Escape.
void escape_match(App& app, std::uint64_t now_ms) {
    leave_through_menu(app, now_ms, [](bool down) { push_key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE, down); });
}

// What a device heard of a match left through the Escape menu: `level`
// first, then silence once the app is back on the menu. Quit fades the round
// out, so the device may take a few frames of the sound falling in between.
void check_heard_until_left(const Heard& heard, std::int16_t level) {
    REQUIRE_FALSE(heard.sounds.empty());
    CHECK(heard.sounds.front() == level);
    CHECK(std::ranges::adjacent_find(heard.sounds, std::ranges::less_equal{}) == heard.sounds.end());
    CHECK(heard.last == 0);
}

// The app with `settings` on Match setup with two teams, the game folder's.
App ready_to_start(const GameWithRecordings& game, const Settings& settings) {
    save_teams(game, {"1-UP", "2-UP"});
    App app = hidden_app(settings);
    to_match_setup(app);
    add_two_teams(app);
    return app;
}

// The app's window, its only one.
SDL_Window* app_window() {
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    REQUIRE(windows != nullptr);
    REQUIRE(count == 1);
    SDL_Window* window = windows[0];
    SDL_free(static_cast<void*>(windows));
    return window;
}

// Whether the app's window holds the mouse (wh::sdl::hold_mouse).
bool mouse_held() {
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    REQUIRE(windows != nullptr);
    const bool held = count == 1 && SDL_GetWindowRelativeMouseMode(windows[0]);
    SDL_free(static_cast<void*>(windows));
    return held;
}

}  // namespace

TEST_CASE("a hidden window draws frames", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    for (int frame = 0; frame < 3; ++frame) {
        const auto drawn = app.draw();
        if (!drawn) {
            FAIL(drawn.error());
        }
    }
}

TEST_CASE("the palette fallback waits for the current toast and is announced once", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    constexpr auto DURATION = wh::app::Toast::SHOWN_MS;
    AppAccess::queue_fallback_behind_notice(app);
    app.advance(0);
    REQUIRE(AppAccess::toast(app).shown());
    app.advance(DURATION);
    REQUIRE(AppAccess::toast(app).shown());
    REQUIRE(app.draw().has_value());
    app.advance(DURATION + 1);
    app.advance(2 * DURATION + 1);
    CHECK_FALSE(AppAccess::toast(app).shown());
    REQUIRE(app.draw().has_value());
    app.advance(3 * DURATION);
    CHECK_FALSE(AppAccess::toast(app).shown());
}

TEST_CASE("a notice shows for the rest of its time after the window was minimised", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint64_t SEEN_MS = 1000;
    constexpr std::uint64_t BACK_MS = 60'000;
    constexpr std::uint64_t GOES_MS = BACK_MS + wh::app::Toast::SHOWN_MS - SEEN_MS;
    App app = hidden_app();
    AppAccess::queue_fallback_behind_notice(app);
    app.advance(0);
    REQUIRE(AppAccess::toast(app).shown());
    if (!minimise_windows()) {
        SKIP("a video driver that can't minimise a window");
    }

    // The loop sleeps on the menu while minimised: a frame, then none until
    // the player is back.
    app.advance(SEEN_MS);
    restore_windows();
    app.advance(BACK_MS);
    app.advance(GOES_MS - 1);
    CHECK(shown_words(AppAccess::ui(app), "toast", "toast-heading") == "Another notice");
    app.advance(GOES_MS);
    REQUIRE(app.draw().has_value());
    CHECK(shown_words(AppAccess::ui(app), "toast", "toast-heading") != "Another notice");
}

TEST_CASE("a global illumination fallback keeps the saved setting and is announced once", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    auto match = wh::game::Match::load(game.recording(), game.game.folder().root(),
                                       wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                       wh::controls::default_bindings());
    REQUIRE(match.has_value());
    Settings settings = game.settings();
    settings.match.lighting = LightingLevel::HIGH;
    const wh::testing::CapturedLogs logs;
    App app = App::create({.settings = settings,
                           .game_folder = game.game.folder().root(),
                           .visibility = Visibility::HIDDEN,
                           .match = std::move(*match)})
                  .value();
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    if (!AppAccess::window_draws(app)) {
        SKIP("no swapchain texture for a hidden window");
    }

    REQUIRE(AppAccess::refuse_global_illumination(app));
    REQUIRE(app.draw().has_value());
    app.advance(0);
    constexpr std::string_view REASON = "radiance cascade allocation failed";
    constexpr std::string_view WARNING =
        "using ordinary lighting for global illumination: radiance cascade allocation failed";
    CHECK(logged(logs, WARNING) == 1);
    CHECK(warned_with(logs, REASON) == 1);
    CHECK(app.settings().match.lighting == LightingLevel::HIGH);
    REQUIRE(AppAccess::toast(app).shown());
    CHECK(AppAccess::ui(app).shows(wh::rmlui::PageLayer::OVERLAY));

    constexpr auto DURATION = wh::app::Toast::SHOWN_MS;
    std::uint64_t now = DURATION;
    app.advance(now);
    CHECK(AppAccess::toast(app).shown());
    now = 2 * DURATION;
    app.advance(now);
    CHECK_FALSE(AppAccess::toast(app).shown());
    for (int frame = 0; frame < 3; ++frame) {
        REQUIRE(app.draw().has_value());
        now += wh::game::FrameClock::FRAME_MS;
        app.advance(now);
    }

    CHECK(logged(logs, WARNING) == 1);
    CHECK(warned_with(logs, REASON) == 1);
    CHECK_FALSE(AppAccess::toast(app).shown());
    CHECK(app.settings().match.lighting == LightingLevel::HIGH);
    CHECK(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
}

TEST_CASE("a palette fallback takes priority over an obsolete global illumination notice", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The long recording's blast has particles in view, which need an effect
    // buffer after the cascades fail; refusing that buffer sends the match
    // all the way to the palette path.
    constexpr std::uint64_t BLAST_MS = 29'500;
    const GameWithRecordings game;
    auto match = wh::game::Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-long.WAgame", game.game.folder().root(),
                                       wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                       wh::controls::default_bindings());
    REQUIRE(match.has_value());
    Settings settings = game.settings();
    settings.match.lighting = LightingLevel::HIGH;
    const wh::testing::CapturedLogs logs;
    App app = App::create({.settings = settings,
                           .game_folder = game.game.folder().root(),
                           .visibility = Visibility::HIDDEN,
                           .match = std::move(*match)})
                  .value();
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    if (!AppAccess::window_draws(app)) {
        SKIP("no swapchain texture for a hidden window");
    }

    app.advance(0);
    for (std::uint64_t now = FrameClock::FRAME_MS; now < BLAST_MS; now += FrameClock::FRAME_MS) {
        app.advance(now);
    }
    app.advance(BLAST_MS);

    REQUIRE(AppAccess::refuse_global_illumination(app));
    REQUIRE(AppAccess::refuse_effect_buffers(app));
    REQUIRE(app.draw().has_value());
    const auto* screen = std::get_if<MatchScreen>(&AppAccess::screen(app));
    REQUIRE(screen != nullptr);
    CHECK(screen->fallback_reason() == "effect buffer allocation failed");
    CHECK(screen->global_illumination_fallback_reason() == "radiance cascade allocation failed");
    app.advance(BLAST_MS);
    constexpr std::string_view PALETTE = "using palette rendering for the GPU picture: ";
    constexpr std::string_view ILLUMINATION = "using ordinary lighting for global illumination: ";
    constexpr std::string_view CASCADE_REASON = "radiance cascade allocation failed";
    CHECK(logged(logs, PALETTE) == 1);
    CHECK(logged(logs, ILLUMINATION) == 0);
    CHECK(warned_with(logs, CASCADE_REASON) == 0);
    REQUIRE(AppAccess::toast(app).shown());

    constexpr auto DURATION = wh::app::Toast::SHOWN_MS;
    std::uint64_t now = BLAST_MS + DURATION;
    app.advance(now);
    CHECK(AppAccess::toast(app).shown());
    now = BLAST_MS + (2 * DURATION);
    app.advance(now);
    CHECK_FALSE(AppAccess::toast(app).shown());
    for (int frame = 0; frame < 3; ++frame) {
        REQUIRE(app.draw().has_value());
        now += FrameClock::FRAME_MS;
        app.advance(now);
    }

    CHECK(logged(logs, PALETTE) == 1);
    CHECK(logged(logs, ILLUMINATION) == 0);
    CHECK(warned_with(logs, CASCADE_REASON) == 0);
    CHECK_FALSE(AppAccess::toast(app).shown());
}

TEST_CASE("a palette fallback while global illumination is off leaves the next match's GI warning", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    auto match = wh::game::Match::load(game.recording(), game.game.folder().root(),
                                       wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                       wh::controls::default_bindings());
    REQUIRE(match.has_value());
    Settings settings = game.settings();
    settings.match.lighting = LightingLevel::LOW;
    const wh::testing::CapturedLogs logs;
    App app = App::create({.settings = settings,
                           .game_folder = game.game.folder().root(),
                           .visibility = Visibility::HIDDEN,
                           .match = std::move(*match)})
                  .value();
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    if (!AppAccess::window_draws(app)) {
        SKIP("no swapchain texture for a hidden window");
    }

    REQUIRE(AppAccess::refuse_palette_rendering(app));
    REQUIRE(app.draw().has_value());
    app.advance(0);
    constexpr auto DURATION = wh::app::Toast::SHOWN_MS;
    std::uint64_t now = DURATION;
    app.advance(now);
    REQUIRE(AppAccess::toast(app).shown());
    now = 2 * DURATION;
    app.advance(now);
    REQUIRE_FALSE(AppAccess::toast(app).shown());

    // A fresh match with GI on must still get its own GI fallback warning.
    auto next = wh::game::Match::load(game.recording(), game.game.folder().root(),
                                      wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                      wh::controls::default_bindings());
    REQUIRE(next.has_value());
    wh::game::MatchLook look;
    look.lighting = LightingLevel::HIGH;
    REQUIRE(AppAccess::replace_match(app, std::move(*next), look));
    REQUIRE(AppAccess::refuse_global_illumination(app));
    REQUIRE(app.draw().has_value());
    constexpr std::string_view WARNING =
        "using ordinary lighting for global illumination: radiance cascade allocation failed";
    CHECK(logged(logs, WARNING) == 1);
    app.advance(now);
    CHECK(AppAccess::toast(app).shown());
}

TEST_CASE("a global illumination failure before a palette toast appears still warns once and shows its notice",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    auto first = wh::game::Match::load(game.recording(), game.game.folder().root(),
                                       wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                       wh::controls::default_bindings());
    REQUIRE(first.has_value());
    Settings settings = game.settings();
    settings.match.lighting = LightingLevel::LOW;
    const wh::testing::CapturedLogs logs;
    App app = App::create({.settings = settings,
                           .game_folder = game.game.folder().root(),
                           .visibility = Visibility::HIDDEN,
                           .match = std::move(*first)})
                  .value();
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    if (!AppAccess::window_draws(app)) {
        SKIP("no swapchain texture for a hidden window");
    }

    REQUIRE(AppAccess::refuse_palette_rendering(app));
    REQUIRE(app.draw().has_value());

    // The next match fails GI before the first match's palette toast appears.
    auto next = wh::game::Match::load(game.recording(), game.game.folder().root(),
                                      wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                      wh::controls::default_bindings());
    REQUIRE(next.has_value());
    wh::game::MatchLook look;
    look.lighting = LightingLevel::HIGH;
    REQUIRE(AppAccess::replace_match(app, std::move(*next), look));
    REQUIRE(AppAccess::refuse_global_illumination(app));
    REQUIRE(app.draw().has_value());
    constexpr std::string_view WARNING =
        "using ordinary lighting for global illumination: radiance cascade allocation failed";
    CHECK(logged(logs, WARNING) == 1);

    app.advance(0);
    REQUIRE(AppAccess::toast(app).shown());
    // Drawing under the palette toast must not log the GI warning again.
    REQUIRE(app.draw().has_value());
    CHECK(logged(logs, WARNING) == 1);

    constexpr auto DURATION = wh::app::Toast::SHOWN_MS;
    app.advance(DURATION);
    CHECK(AppAccess::toast(app).shown());
    app.advance(2 * DURATION);
    CHECK(AppAccess::toast(app).shown());
}

TEST_CASE("a queued global illumination notice is dropped when the next match's illumination works", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    auto first = wh::game::Match::load(game.recording(), game.game.folder().root(),
                                       wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                       wh::controls::default_bindings());
    REQUIRE(first.has_value());
    Settings settings = game.settings();
    settings.match.lighting = LightingLevel::LOW;
    const wh::testing::CapturedLogs logs;
    App app = App::create({.settings = settings,
                           .game_folder = game.game.folder().root(),
                           .visibility = Visibility::HIDDEN,
                           .match = std::move(*first)})
                  .value();
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    if (!AppAccess::window_draws(app)) {
        SKIP("no swapchain texture for a hidden window");
    }

    REQUIRE(AppAccess::refuse_palette_rendering(app));
    REQUIRE(app.draw().has_value());

    // Queue GI's failure notice behind the first match's palette toast.
    auto failing = wh::game::Match::load(game.recording(), game.game.folder().root(),
                                         wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                         wh::controls::default_bindings());
    REQUIRE(failing.has_value());
    wh::game::MatchLook look;
    look.lighting = LightingLevel::HIGH;
    REQUIRE(AppAccess::replace_match(app, std::move(*failing), look));
    REQUIRE(AppAccess::refuse_global_illumination(app));
    REQUIRE(app.draw().has_value());
    constexpr std::string_view WARNING =
        "using ordinary lighting for global illumination: radiance cascade allocation failed";
    CHECK(logged(logs, WARNING) == 1);
    app.advance(0);
    REQUIRE(AppAccess::toast(app).shown());

    // Leaving that match for one whose global illumination works cancels the
    // notice still waiting behind the palette toast.
    auto working = wh::game::Match::load(game.recording(), game.game.folder().root(),
                                         wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                         wh::controls::default_bindings());
    REQUIRE(working.has_value());
    REQUIRE(AppAccess::replace_match(app, std::move(*working), look));
    const auto* screen = std::get_if<MatchScreen>(&AppAccess::screen(app));
    REQUIRE(screen != nullptr);
    REQUIRE(app.draw().has_value());
    CHECK_FALSE(screen->global_illumination_fallback_reason());

    constexpr auto DURATION = wh::app::Toast::SHOWN_MS;
    app.advance(DURATION);
    CHECK(AppAccess::toast(app).shown());
    app.advance(2 * DURATION);
    CHECK_FALSE(AppAccess::toast(app).shown());
    REQUIRE(app.draw().has_value());
    app.advance(3 * DURATION);
    CHECK_FALSE(AppAccess::toast(app).shown());
    CHECK(logged(logs, WARNING) == 1);

    // Another match that fails global illumination logs no second warning; its
    // notice is still delivered because the earlier queued one was cancelled.
    auto another = wh::game::Match::load(game.recording(), game.game.folder().root(),
                                         wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                         wh::controls::default_bindings());
    REQUIRE(another.has_value());
    REQUIRE(AppAccess::replace_match(app, std::move(*another), look));
    REQUIRE(AppAccess::refuse_global_illumination(app));
    REQUIRE(app.draw().has_value());
    CHECK(logged(logs, WARNING) == 1);
    const auto* another_screen = std::get_if<MatchScreen>(&AppAccess::screen(app));
    REQUIRE(another_screen != nullptr);
    REQUIRE(another_screen->global_illumination_fallback_reason());
    app.advance(4 * DURATION);
    CHECK(AppAccess::toast(app).shown());
}

TEST_CASE("a queued global illumination notice is cleared before leaving its replay", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    Settings settings = game.settings();
    settings.match.lighting = LightingLevel::HIGH;
    const wh::testing::CapturedLogs logs;
    App app = on_replays(settings);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    if (!AppAccess::window_draws(app)) {
        SKIP("no swapchain texture for a hidden window");
    }

    REQUIRE(AppAccess::refuse_global_illumination(app));
    REQUIRE(app.draw().has_value());
    constexpr std::string_view WARNING =
        "using ordinary lighting for global illumination: radiance cascade allocation failed";
    CHECK(logged(logs, WARNING) == 1);
    REQUIRE_FALSE(AppAccess::toast(app).shown());

    // Escape leaves the replay; the main loop advances before drawing the
    // menu, so the stale queued notice must already be cancelled.
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    app.advance(0);
    CHECK_FALSE(AppAccess::toast(app).shown());
    REQUIRE(app.draw().has_value());
    app.advance(wh::app::Toast::SHOWN_MS);
    app.advance(2 * wh::app::Toast::SHOWN_MS);
    CHECK_FALSE(AppAccess::toast(app).shown());
    CHECK(logged(logs, WARNING) == 1);
}

TEST_CASE("an app given no match starts on the menu, which time leaves as it is", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    app.advance(0);
    app.advance(TIME_LATER_MS);
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(app.draw().has_value());
}

TEST_CASE("a quit stops the app", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();
    REQUIRE(app.running());

    push(SDL_EVENT_QUIT);
    app.handle_events();
    CHECK_FALSE(app.running());
}

TEST_CASE("a window close request stops the app", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();
    REQUIRE(app.running());

    push(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
    app.handle_events();
    CHECK_FALSE(app.running());
}

TEST_CASE("the menu hears Page Down before its pages, and Quit's Enter stops the app", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();
    REQUIRE(app.running());

    // Page Down opens Replays with the focus on its tab, two tabs before
    // Quit. Had it gone to the Game page, two tabs from PLAY would be the
    // Replays tab.
    for (const auto& [scancode, keycode] :
         {std::pair(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN), std::pair(SDL_SCANCODE_TAB, SDLK_TAB),
          std::pair(SDL_SCANCODE_TAB, SDLK_TAB), std::pair(SDL_SCANCODE_RETURN, SDLK_RETURN)}) {
        push_key(scancode, keycode, true);
        push_key(scancode, keycode, false);
    }

    app.handle_events();
    CHECK_FALSE(app.running());
}

TEST_CASE("the app keeps the settings it opens the window with", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Settings settings;
    settings.window = {.width = 800, .height = 600, .maximized = true};
    const App app = hidden_app(settings);
    CHECK(app.settings() == settings);
}

TEST_CASE("a resize is the size to keep", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();

    push_resized(1024, 600);
    app.handle_events();
    CHECK(app.settings().window == Settings::Window{.width = 1024, .height = 600, .maximized = false});
}

TEST_CASE("a maximize keeps the size from before it, for the restore", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();

    push_resized(1024, 600);
    push(SDL_EVENT_WINDOW_MAXIMIZED);
    push_resized(1920, 1080);
    app.handle_events();
    CHECK(app.settings().window == Settings::Window{.width = 1024, .height = 600, .maximized = true});

    push(SDL_EVENT_WINDOW_RESTORED);
    push_resized(1024, 600);
    push_resized(900, 500);
    app.handle_events();
    CHECK(app.settings().window == Settings::Window{.width = 900, .height = 500, .maximized = false});
}

TEST_CASE("a run that opens maximized keeps the size a restore returns to", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Settings settings;
    settings.window = {.width = 800, .height = 600, .maximized = true};
    App app = hidden_app(settings);
    app.handle_events();

    push_resized(1920, 1080);
    app.handle_events();
    CHECK(app.settings().window == settings.window);

    push(SDL_EVENT_WINDOW_RESTORED);
    app.handle_events();
    CHECK(app.settings().window == Settings::Window{.width = 800, .height = 600, .maximized = false});
}

TEST_CASE("fullscreen keeps the size from before it, for leaving it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();

    push_resized(1024, 600);
    push(SDL_EVENT_WINDOW_ENTER_FULLSCREEN);
    push_resized(1920, 1080);
    app.handle_events();
    CHECK(app.settings().window == Settings::Window{.width = 1024, .height = 600, .fullscreen = true});

    push(SDL_EVENT_WINDOW_LEAVE_FULLSCREEN);
    push_resized(1024, 600);
    app.handle_events();
    CHECK(app.settings().window == Settings::Window{.width = 1024, .height = 600});
}

TEST_CASE("a maximized window that goes fullscreen keeps its maximize, for leaving it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();

    push(SDL_EVENT_WINDOW_MAXIMIZED);
    push_resized(1920, 1040);
    // As Windows sends them: the window is restored on its way to fullscreen.
    push(SDL_EVENT_WINDOW_ENTER_FULLSCREEN);
    push(SDL_EVENT_WINDOW_RESTORED);
    push_resized(1920, 1080);
    app.handle_events();
    const Settings::Window defaults;
    CHECK(app.settings().window ==
          Settings::Window{.width = defaults.width, .height = defaults.height, .maximized = true, .fullscreen = true});

    push(SDL_EVENT_WINDOW_LEAVE_FULLSCREEN);
    push_resized(defaults.width, defaults.height);
    push(SDL_EVENT_WINDOW_MAXIMIZED);
    push_resized(1920, 1040);
    app.handle_events();
    CHECK(app.settings().window ==
          Settings::Window{.width = defaults.width, .height = defaults.height, .maximized = true});
}

TEST_CASE("the Display section's Window stepper changes the app's window", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();
    // Hidden, the app's window, its only one, keeps fullscreen for when it shows.
    const auto fullscreen = [] {
        int count = 0;
        SDL_Window** windows = SDL_GetWindows(&count);
        REQUIRE(windows != nullptr);
        REQUIRE(count == 1);
        const bool is = (SDL_GetWindowFlags(*windows) & SDL_WINDOW_FULLSCREEN) != 0;
        SDL_free(static_cast<void*>(windows));
        return is;
    };
    const auto press = [&app](SDL_Scancode scancode, SDL_Keycode keycode) {
        push_key(scancode, keycode, true);
        push_key(scancode, keycode, false);
        app.handle_events();
    };
    REQUIRE_FALSE(fullscreen());

    // The stepper follows the window as the window says it went, from the
    // next frame.
    const auto window_went = [&app](SDL_EventType type) {
        push_window_event(type);
        app.handle_events();
        CHECK(app.draw().has_value());
    };

    // Two tabs along is Settings; the section after its first, E, is the
    // display, which opens on the stepper. Right steps it to fullscreen,
    // and Left back; Enter goes the other way each press.
    press(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    press(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    press(SDL_SCANCODE_E, SDLK_E);
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    CHECK(fullscreen());
    window_went(SDL_EVENT_WINDOW_ENTER_FULLSCREEN);
    press(SDL_SCANCODE_LEFT, SDLK_LEFT);
    CHECK_FALSE(fullscreen());
    window_went(SDL_EVENT_WINDOW_LEAVE_FULLSCREEN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(fullscreen());
    window_went(SDL_EVENT_WINDOW_ENTER_FULLSCREEN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK_FALSE(fullscreen());
    CHECK(app.running());
}

TEST_CASE("the menu opens in silence, and its moves and presses play the run's game folder's sounds", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TempFolder temp("wh-app-core-tests");
    write_button_sounds(temp.root());
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        // SDL's disk driver writes what the app's sound plays to a file,
        // which is read once the app is gone.
        const DiskAudio disk(device);
        // The run's folder, as --game-dir gives it, over the settings' none.
        App app = hidden_app(Settings{}, temp.root());
        opened = audio_driver() == "disk";
        app.handle_events();
        disk.let_play();

        // Up moves the focus onto the Game tab, a hover; Enter presses it,
        // a click.
        push_key(SDL_SCANCODE_UP, SDLK_UP, true);
        push_key(SDL_SCANCODE_UP, SDLK_UP, false);
        app.handle_events();
        disk.let_play();

        push_key(SDL_SCANCODE_RETURN, SDLK_RETURN, true);
        push_key(SDL_SCANCODE_RETURN, SDLK_RETURN, false);
        app.handle_events();
        disk.let_play();
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    // At the settings' volume, half by default.
    const auto at_default = [&temp](ButtonSound sound) {
        return button_level_at(sound, Settings::Sound::DEFAULT_VOLUME, temp.root(), wh::sound::SOUND_RATE);
    };
    CHECK(heard_in(device).sounds == std::vector{at_default(ButtonSound::HOVER), at_default(ButtonSound::CLICK)});
}

TEST_CASE("the menu's music plays while the app shows its menu, silent while the window hasn't the keyboard", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TempFolder temp("wh-app-core-tests");
    write_menu_music(temp.root());
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        Settings settings;
        settings.game.folder = temp.root();
        // A hidden window opens without the keyboard, as one behind another
        // window does.
        App app = hidden_app(settings);
        opened = audio_driver() == "disk";
        app.handle_events();
        disk.let_play();

        push(SDL_EVENT_WINDOW_FOCUS_GAINED);
        app.handle_events();
        disk.let_play();

        push(SDL_EVENT_WINDOW_FOCUS_LOST);
        app.handle_events();
        disk.let_play();

        push(SDL_EVENT_WINDOW_FOCUS_GAINED);
        app.handle_events();
        disk.let_play();
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    // Silence until the window has the keyboard, the music, the silence of
    // the background, and the music again, at the settings' volume, half by
    // default.
    const Heard heard = heard_in(device);
    const std::int16_t music = music_level_at(Settings::Sound::DEFAULT_VOLUME, temp.root(), wh::sound::SOUND_RATE);
    CHECK(heard.sounds == std::vector{music, music});
    CHECK(heard.first == 0);
}

TEST_CASE("an app whose settings have the sound in the background on plays the menu's music behind another window",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TempFolder temp("wh-app-core-tests");
    write_menu_music(temp.root());
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        Settings settings;
        settings.game.folder = temp.root();
        settings.sound.in_background = true;
        // A hidden window opens without the keyboard, as one behind another
        // window does.
        App app = hidden_app(settings);
        opened = audio_driver() == "disk";
        app.handle_events();
        disk.let_play();
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    // The music, though the window never had the keyboard, to the end.
    const Heard heard = heard_in(device);
    const std::int16_t music = music_level_at(Settings::Sound::DEFAULT_VOLUME, temp.root(), wh::sound::SOUND_RATE);
    CHECK(heard.sounds == std::vector{music});
    CHECK(heard.last == music);
}

TEST_CASE("with no game folder the app's menu plays no music", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        App app = hidden_app();
        opened = audio_driver() == "disk";
        app.handle_events();
        disk.let_play();
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    const Heard heard = heard_in(device);
    CHECK(heard.frames > 0);
    CHECK(heard.sounds.empty());
}

TEST_CASE("keys and typed text are handled and the app keeps running", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();

    push_key_a(true);
    push_key_a(false);
    push_text("a");
    app.handle_events();
    CHECK(app.running());
}

TEST_CASE("mouse events are handled and the app keeps running", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();

    push_button(true);
    push_motion(1.5F, -2.0F);
    push_wheel(1);
    push_button(false);
    push(SDL_EVENT_WINDOW_MOUSE_LEAVE);
    app.handle_events();
    CHECK(app.running());
}

TEST_CASE("the menu keeps the presses from the game, but not the releases", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();
    // The page lays itself out as it draws.
    if (const auto drawn = app.draw(); !drawn) {
        FAIL(drawn.error());
    }

    // The Game page is on the menu layer, so it takes every press, even one
    // it has no use for.
    push_button(true);
    app.handle_events();
    CHECK(AppAccess::game_input(app).devices().presses(MouseButton::LEFT) == 0);
    push_button(false);
    app.handle_events();
    CHECK_FALSE(AppAccess::game_input(app).devices().down(MouseButton::LEFT));

    push_key_a(true);
    app.handle_events();
    CHECK(AppAccess::game_input(app).devices().presses(Key::A) == 0);
    // The release reaches the game, which lets go of nothing.
    push_key_a(false);
    app.handle_events();
    CHECK_FALSE(AppAccess::game_input(app).devices().down(Key::A));
}

TEST_CASE("the menu keeps a gamepad's presses from the game, but not the releases, and the stick at rest", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GamepadsInBackground background;
    App app = hidden_app();
    app.handle_events();
    if (const auto drawn = app.draw(); !drawn) {
        FAIL(drawn.error());
    }

    VirtualGamepad gamepad;
    app.handle_events();

    // Taken by the Game page, as South presses PLAY.
    gamepad.press(SDL_GAMEPAD_BUTTON_SOUTH, true);
    gamepad.press(SDL_GAMEPAD_BUTTON_NORTH, true);
    app.handle_events();
    CHECK(AppAccess::game_input(app).devices().presses(GamepadButton::SOUTH) == 0);
    CHECK(AppAccess::game_input(app).devices().presses(GamepadButton::NORTH) == 0);
    gamepad.press(SDL_GAMEPAD_BUTTON_SOUTH, false);
    gamepad.press(SDL_GAMEPAD_BUTTON_NORTH, false);
    app.handle_events();
    CHECK_FALSE(AppAccess::game_input(app).devices().down(GamepadButton::SOUTH));
    CHECK(app.running());

    gamepad.move(SDL_GAMEPAD_AXIS_LEFTX, 30000);
    gamepad.move(SDL_GAMEPAD_AXIS_RIGHTY, -30000);
    app.handle_events();
    CHECK(AppAccess::game_input(app).devices().axis(GamepadAxis::LEFT_X) == 0);
    CHECK(AppAccess::game_input(app).devices().axis(GamepadAxis::RIGHT_Y) == 0);

    // Removing the gamepad while it holds a direction leaves the app running.
    gamepad.press(SDL_GAMEPAD_BUTTON_DPAD_UP, true);
    app.handle_events();
    gamepad.detach();
    app.handle_events();
    CHECK(app.running());
}

TEST_CASE("a recording's match leaves a gamepad's right stick to the game, and scrolls its view by it", "[app]") {
    constexpr Sint16 PUSHED = 30000;
    constexpr std::string_view SCROLLS = "the match's view scrolls by a gamepad's stick";

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GamepadsInBackground background;
    const wh::testing::CapturedLogs logs;
    const GameWithRecordings game;
    App app = on_replays(game.settings());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));

    // A stick at rest scrolls nothing.
    VirtualGamepad gamepad;
    app.handle_events();
    app.advance(0);
    app.advance(FrameClock::FRAME_MS);
    CHECK(logged(logs, SCROLLS) == 0);

    gamepad.move(SDL_GAMEPAD_AXIS_RIGHTX, PUSHED);
    gamepad.move(SDL_GAMEPAD_AXIS_RIGHTY, static_cast<Sint16>(-PUSHED));
    app.handle_events();
    CHECK(AppAccess::game_input(app).devices().axis(GamepadAxis::RIGHT_X) == PUSHED);
    CHECK(AppAccess::game_input(app).devices().axis(GamepadAxis::RIGHT_Y) == -PUSHED);

    // The match's screen has the stick from the app, each frame of its time.
    app.advance(FrameClock::FRAME_MS * 2);
    CHECK(logged(logs, SCROLLS) == 1);
    CHECK(std::get<MatchScreen>(AppAccess::screen(app)).match().steps() == 2);

    // The log says so once a match.
    app.advance(FrameClock::FRAME_MS * 3);
    CHECK(logged(logs, SCROLLS) == 1);
    CHECK(app.draw().has_value());
    CHECK(app.running());
}

TEST_CASE("a match's zoom has the triggers the player put on it from the app, and none taken off it", "[app]") {
    constexpr Sint16 PULLED = 30000;
    constexpr std::string_view ZOOMS = "the match zooms by a control held";

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GamepadsInBackground background;
    const wh::testing::CapturedLogs logs;
    const GameWithRecordings game;
    // Zoom in on Z, so RT zooms nothing; LT still zooms out.
    Settings settings = game.settings();
    settings.controls.bindings.bind(wh::controls::Action::ZOOM_IN, {{.control = Key::Z}});
    App app = on_replays(settings);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    VirtualGamepad gamepad;
    app.handle_events();
    app.advance(0);

    const auto pulled = [&](SDL_GamepadAxis trigger, std::uint64_t now_ms) {
        gamepad.move(trigger, PULLED);
        app.handle_events();
        app.advance(now_ms);
        gamepad.move(trigger, 0);
        app.handle_events();
        app.advance(now_ms + FrameClock::FRAME_MS);
    };
    pulled(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, FrameClock::FRAME_MS);
    CHECK(logged(logs, ZOOMS) == 0);
    pulled(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 3 * FrameClock::FRAME_MS);
    CHECK(logged(logs, ZOOMS) == 1);
    CHECK(app.running());
}

TEST_CASE("the Replays page plays the recording chosen, and Escape comes back to the page", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(game.settings());

    // The first recording is lit as the page opens, and Enter plays it.
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    app.advance(0);
    app.advance(FrameClock::FRAME_MS);
    CHECK(std::get<MatchScreen>(AppAccess::screen(app)).match().steps() == 1);
    CHECK(app.draw().has_value());
    // A recording holds the mouse as a played match does, so the mouse
    // moves the camera and never leaves the window.
    CHECK(mouse_held());

    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::REPLAYS);
    CHECK(app.running());
    CHECK_FALSE(mouse_held());

    // The page lists the recordings again, with the focus back on the one
    // played: Down from it is the next row, the file that isn't one.
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(AppAccess::toast(app).shown());
}

TEST_CASE("a recording from the Replays page goes back to the page once it has played to its end", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint64_t MOST_TIME_MS = 60ULL * 60 * 1000;
    constexpr std::uint64_t BIG_STEP_MS = FrameClock::MOST_GAP_MS / FrameClock::FRAME_MS * FrameClock::FRAME_MS;

    const GameWithRecordings game;
    App app = on_replays(game.settings());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    CHECK(mouse_held());

    // Played through, its fade to black and all, with nothing pressed.
    std::optional<wh::game::MatchEnd> end;
    for (std::uint64_t now = 0; now <= MOST_TIME_MS && !end; now += BIG_STEP_MS) {
        app.advance(now);
        end = std::get<MatchScreen>(AppAccess::screen(app)).match().end();
    }

    REQUIRE(end);
    CHECK(end != wh::game::MatchEnd::UNPORTED_STEP);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::REPLAYS);
    CHECK_FALSE(AppAccess::toast(app).shown());
    CHECK_FALSE(mouse_held());
    CHECK(app.running());
    CHECK(app.draw().has_value());

    // The focus is back on the row played, and Enter plays it again.
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
}

TEST_CASE("a recording SDL draws has WORMHEAD's mark over it, which goes as the menu comes back", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(game.settings());
    REQUIRE(app.settings().window.backend == DrawBackend::SDL);
    CHECK_FALSE(AppAccess::match_mark(app).shown());

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    app.advance(0);
    CHECK(AppAccess::match_mark(app).shown());
    CHECK(app.draw().has_value());

    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    app.advance(FrameClock::FRAME_MS);
    CHECK_FALSE(AppAccess::match_mark(app).shown());
    CHECK(app.draw().has_value());
}

TEST_CASE("the Replays card shows the lit row's map once it is read, as the frames go on", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(game.settings());
    const wh::testing::CapturedLogs logs;
    app.handle_events();
    CHECK(logged(logs, "the Replays card ") == 0);

    CHECK(map_shown(app, logs));
    CHECK(logged(logs, "the Replays card has no map") == 0);
    CHECK(app.draw().has_value());

    // Back on the page after another, its row is lit again, and the map
    // kept shows at once.
    press(SDL_SCANCODE_PAGEUP, SDLK_PAGEUP);
    app.handle_events();
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() != MenuPage::REPLAYS);
    press(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    app.handle_events();
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::REPLAYS);
    CHECK(logged(logs, "the Replays card shows the lit recording's map") == 2);
    REQUIRE(app.draw().has_value());
}

TEST_CASE("back on the Replays page, the row lit last is lit again, not the first", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(game.settings());
    const wh::testing::CapturedLogs logs;
    REQUIRE(app.draw().has_value());

    // The second row is the file that isn't a recording: Enter on it plays
    // nothing.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(logged(logs, "broken.WAgame doesn't play: ") == 1);

    // A tab away and back, it is still the row lit, so Enter tries it again
    // and doesn't play the first.
    press(SDL_SCANCODE_PAGEUP, SDLK_PAGEUP);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() != MenuPage::REPLAYS);
    press(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::REPLAYS);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(logged(logs, "broken.WAgame doesn't play: ") == 2);

    // Up from it is the first recording, which plays.
    press(SDL_SCANCODE_UP, SDLK_UP);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
}

TEST_CASE("the Replays card's PLAY REPLAY plays the lit row, which Right reaches", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(game.settings());
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
}

TEST_CASE(
    "a recording loads on the loading screen: the menu until it is set up, then the loading screen, then its match",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Held at its set-up, at two of its sound's steps, 4% of them apart, and
    // once its sound is handed over: the loading screen read at each.
    constexpr std::int32_t FIRST_HOLD = 60;
    constexpr std::int32_t SECOND_HOLD = 100;
    // Long past the time the loading screen takes to fill.
    constexpr std::uint64_t PACED_MS = 60'000;
    const GameWithRecordings game;
    App app = on_replays(with_wa_loading_screen(game.settings()));
    std::promise<void> set_up;
    std::promise<void> loaded;
    std::promise<void> first_held;
    std::promise<void> second_held;
    std::promise<void> sound_held;
    const std::shared_future<void> may_set_up = set_up.get_future().share();
    const std::shared_future<void> may_load = loaded.get_future().share();
    const std::shared_future<void> past_first = first_held.get_future().share();
    const std::shared_future<void> past_second = second_held.get_future().share();
    const std::shared_future<void> past_sound = sound_held.get_future().share();
    const auto made = std::make_shared<std::atomic<std::int32_t>>(0);
    AppAccess::load_match(app,
                          [&game, may_set_up, may_load, past_first, past_second, past_sound,
                           made](const wh::game::MatchLoadSteps& steps) {
                              may_set_up.wait();
                              const wh::game::MatchLoadSteps held{
                                  .set_up =
                                      [&steps, may_load](std::int32_t total) {
                                          steps.set_up(total);
                                          may_load.wait();
                                      },
                                  .heard =
                                      [&steps, past_sound](const std::shared_ptr<wh::sound::MatchSound>& sound) {
                                          steps.heard(sound);
                                          past_sound.wait();
                                      },
                                  .step =
                                      [&steps, past_first, past_second, made] {
                                          steps.step();
                                          const std::int32_t step = ++*made;
                                          if (step == FIRST_HOLD) {
                                              past_first.wait();
                                          } else if (step == SECOND_HOLD) {
                                              past_second.wait();
                                          }
                                      }};
                              return wh::game::Match::load(
                                  game.recording(), game.game.folder().root(),
                                  wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                  wh::controls::default_bindings(), held);
                          },
                          {.replay_row = std::size_t{0}});

    // The menu, its pages shown and drawn and the Please wait box over them,
    // while the land is made; nothing pressed reaches it. A minimized window
    // wakes for the loading.
    const auto loading = [&app] { return std::holds_alternative<LoadingScreen>(AppAccess::screen(app)); };
    REQUIRE(loading());
    CHECK(AppAccess::wakes_minimized(app));
    press(SDL_SCANCODE_PAGEUP, SDLK_PAGEUP);
    app.handle_events();
    REQUIRE(loading());
    CHECK(AppAccess::ui(app).shows(wh::rmlui::PageLayer::MENU));
    CHECK(AppAccess::ui(app).shows(wh::rmlui::PageLayer::DIALOG));
    CHECK(shown_words(AppAccess::ui(app), "please-wait", "please-wait") == "Please wait... working...");
    CHECK(shown_cursor(AppAccess::ui(app), "please-wait", "please-wait-page") == "wait");
    CHECK(app.draw().has_value());
    CHECK(AppAccess::draw_world(app).has_value());
    CHECK_FALSE(AppAccess::loading_screen_drawn(std::get<LoadingScreen>(AppAccess::screen(app))));

    // Set up, the loading screen in the menu's place, drawn over it.
    set_up.set_value();
    CHECK(wh::test::until([&app] {
        app.handle_events();
        return !AppAccess::ui(app).shows(wh::rmlui::PageLayer::MENU);
    }));
    REQUIRE(loading());
    CHECK_FALSE(AppAccess::ui(app).shows(wh::rmlui::PageLayer::DIALOG));
    CHECK(app.draw().has_value());
    CHECK(AppAccess::draw_world(app).has_value());
    CHECK(AppAccess::loading_screen_drawn(std::get<LoadingScreen>(AppAccess::screen(app))));

    // With the window put in front and then behind another, the icon
    // doesn't move: the hidden window starts without the keyboard's focus.
    push(SDL_EVENT_WINDOW_FOCUS_GAINED);
    push(SDL_EVENT_WINDOW_FOCUS_LOST);
    app.handle_events();
    loaded.set_value();
    REQUIRE(wh::test::until([&app, made] {
        app.handle_events();
        return made->load() == FIRST_HOLD;
    }));
    app.handle_events();
    REQUIRE(loading());
    CHECK_FALSE(AppAccess::loading_phase(std::get<LoadingScreen>(AppAccess::screen(app))).has_value());

    // In front again, it does, once the screen's pace lets a step past the
    // first through.
    push(SDL_EVENT_WINDOW_FOCUS_GAINED);
    app.handle_events();
    first_held.set_value();
    REQUIRE(wh::test::until([&app, made] {
        app.handle_events();
        return made->load() == SECOND_HOLD;
    }));
    app.advance(PACED_MS);
    app.handle_events();
    REQUIRE(loading());
    CHECK(AppAccess::loading_phase(std::get<LoadingScreen>(AppAccess::screen(app))).has_value());

    // Its sound loaded, the app mixes it: the ticks are heard.
    second_held.set_value();
    REQUIRE(wh::test::until([&app] {
        app.handle_events();
        return AppAccess::heard_match(app) != nullptr;
    }));
    REQUIRE(loading());
    CHECK(AppAccess::heard_match(app) == std::get<LoadingScreen>(AppAccess::screen(app)).sound().get());

    sound_held.set_value();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    CHECK(std::get<MatchScreen>(AppAccess::screen(app)).match().steps() == 0);
    CHECK(app.draw().has_value());

    // Back from it, on the Replays page it played from: the PAGEUP pressed
    // while it loaded went nowhere.
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::REPLAYS);
}

TEST_CASE("a match loaded sooner than the loading screen fills stays on it until the screen has shown its steps",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The steps made at once, in a time the screen's pace counts from its
    // first frame after the set-up.
    constexpr std::int32_t TOTAL = 10;
    constexpr std::uint64_t START_MS = 1000;
    // Half way through the screen's fill time.
    constexpr std::uint64_t PART_MS = wh::app::LOADING_FILL_MS / 2;
    static_assert(PART_MS > 0);
    constexpr std::uint64_t PACED_MS = 60'000;
    const GameWithRecordings game;
    App app = on_replays(with_wa_loading_screen(game.settings()));
    app.advance(START_MS);
    AppAccess::load_match(app,
                          [](const wh::game::MatchLoadSteps& steps) -> std::expected<wh::game::Match, std::string> {
                              steps.set_up(TOTAL);
                              for (std::int32_t step = 0; step < TOTAL; ++step) {
                                  steps.step();
                              }

                              return std::unexpected("the test stops it");
                          },
                          {.replay_row = std::nullopt});
    const auto loading = [&app] { return std::get_if<LoadingScreen>(&AppAccess::screen(app)); };
    REQUIRE(wh::test::until([&app, &loading] {
        app.handle_events();
        return loading() == nullptr || AppAccess::loading_ended(*loading());
    }));

    // Its loading ended, the screen holds for its pace.
    REQUIRE(loading() != nullptr);
    app.handle_events();
    REQUIRE(loading() != nullptr);
    app.advance(START_MS + PART_MS);
    app.handle_events();
    REQUIRE(loading() != nullptr);

    // Once the pace has run out, its last step shown, the app goes on.
    app.advance(START_MS + PACED_MS);
    app.handle_events();
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(AppAccess::toast(app).shown());
}

TEST_CASE("a match loads in the modern way under the menu, which goes on and then opens over the match as it plays",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint64_t START_MS = 1000;
    // Far longer than a match takes to load.
    constexpr std::uint64_t LONG_LOADING_MS = 5000;
    const GameWithRecordings game;
    App app = on_replays(game.settings());
    app.advance(START_MS);
    std::promise<void> load;
    const std::shared_future<void> may_load = load.get_future().share();
    AppAccess::load_match(app,
                          [may_load, recording = game.recording(), folder = game.game.folder().root()](
                              const wh::game::MatchLoadSteps& steps) -> std::expected<wh::game::Match, std::string> {
                              may_load.wait();
                              return wh::game::Match::load(recording, folder,
                                                           wh::testing::folder_builtin_schemes(folder),
                                                           wh::controls::default_bindings(), steps);
                          },
                          {.replay_row = std::size_t{0}});

    // No loading screen of WA's and no Please wait box, however long it
    // takes: the menu goes on as it was, its music too, its pages shown and
    // the spinner in their corner.
    const auto loading = [&app] { return std::get_if<LoadingScreen>(&AppAccess::screen(app)); };
    REQUIRE(loading() != nullptr);
    CHECK(loading()->modern());
    for (const std::uint64_t now_ms : {START_MS, START_MS + LONG_LOADING_MS}) {
        app.advance(now_ms);
        app.handle_events();
        REQUIRE(loading() != nullptr);
        CHECK(app.draw().has_value());
        CHECK(AppAccess::ui(app).shows(wh::rmlui::PageLayer::MENU));
        CHECK_FALSE(AppAccess::ui(app).shows(wh::rmlui::PageLayer::DIALOG));
        CHECK(spinner_shown(app));
        CHECK(AppAccess::menu_music_on(app));
        CHECK_FALSE(AppAccess::entrance(app).has_value());
        CHECK(AppAccess::draw_world(app).has_value());
        CHECK_FALSE(AppAccess::loading_screen_drawn(*loading()));
    }

    // Loaded, the match shows at once, with no wait for the ticks' pace, and
    // the menu as it was then opens over it as it plays, the spinner gone
    // from it.
    const std::uint64_t shown_ms = START_MS + LONG_LOADING_MS;
    load.set_value();
    REQUIRE(wh::test::until([&app] {
        app.handle_events();
        return std::holds_alternative<MatchScreen>(AppAccess::screen(app));
    }));
    CHECK(app.draw().has_value());
    CHECK_FALSE(AppAccess::ui(app).shows(wh::rmlui::PageLayer::DIALOG));
    CHECK_FALSE(AppAccess::ui(app).shows(wh::rmlui::PageLayer::MENU));
    CHECK_FALSE(spinner_shown(app));
    CHECK_FALSE(AppAccess::menu_music_on(app));
    REQUIRE(AppAccess::entrance(app).has_value());
    CHECK(AppAccess::heard_match(app) == std::get<MatchScreen>(AppAccess::screen(app)).match().sound().get());
    app.advance(shown_ms + (Porthole::TAKES_MS / 2));
    app.handle_events();
    CHECK(AppAccess::entrance(app).has_value());
    CHECK(app.draw().has_value());

    // Opened, it is gone, and the match has played on beneath it.
    app.advance(shown_ms + Porthole::TAKES_MS);
    app.handle_events();
    CHECK_FALSE(AppAccess::entrance(app).has_value());
    CHECK(std::get<MatchScreen>(AppAccess::screen(app)).match().steps() > 0);
    CHECK(app.draw().has_value());
}

TEST_CASE("a match that doesn't load in the modern way goes back to the menu, and a toast says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(game.settings());
    AppAccess::load_match(app,
                          [](const wh::game::MatchLoadSteps& steps) -> std::expected<wh::game::Match, std::string> {
                              steps.set_up(1);
                              steps.step();
                              return std::unexpected("the test stops it");
                          },
                          {.replay_row = std::nullopt});
    REQUIRE(std::holds_alternative<LoadingScreen>(AppAccess::screen(app)));
    REQUIRE(std::get<LoadingScreen>(AppAccess::screen(app)).modern());
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(app.draw().has_value());
    CHECK_FALSE(AppAccess::entrance(app).has_value());
    CHECK_FALSE(spinner_shown(app));
    CHECK(AppAccess::ui(app).shows(wh::rmlui::PageLayer::MENU));
    CHECK(AppAccess::toast(app).shown());
}

TEST_CASE("a match left before the menu has opened over it has the menu close in over the screen as it was", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(game.settings());
    AppAccess::load_match(app,
                          [recording = game.recording(), folder = game.game.folder().root()](
                              const wh::game::MatchLoadSteps& steps) -> std::expected<wh::game::Match, std::string> {
                              return wh::game::Match::load(recording, folder,
                                                           wh::testing::folder_builtin_schemes(folder),
                                                           wh::controls::default_bindings(), steps);
                          },
                          {.replay_row = std::size_t{0}});
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    REQUIRE(AppAccess::entrance(app).has_value());
    // Not opening yet: the menu covers the match.
    const std::vector<std::uint8_t> menu = AppAccess::entrance_picture(app);

    // The menu closes in over the screen as the match was left: the menu
    // still over the match, not the bare match.
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK_FALSE(AppAccess::entrance(app).has_value());
    REQUIRE(AppAccess::exit(app).has_value());
    CHECK(near_picture(AppAccess::exit_picture(app), menu));
    CHECK(app.draw().has_value());
}

TEST_CASE("the Replays page closes in over a recording left in the modern way, its music on", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Long after the menu opened over the match, and a while after the
    // match was left, as making the menu again takes one.
    constexpr std::uint64_t PLAYED_MS = 2000;
    constexpr std::uint64_t MENU_MADE_MS = 2500;
    const GameWithRecordings game;
    App app = on_replays(game.settings());
    AppAccess::load_match(app,
                          [recording = game.recording(), folder = game.game.folder().root()](
                              const wh::game::MatchLoadSteps& steps) -> std::expected<wh::game::Match, std::string> {
                              return wh::game::Match::load(recording, folder,
                                                           wh::testing::folder_builtin_schemes(folder),
                                                           wh::controls::default_bindings(), steps);
                          },
                          {.replay_row = std::size_t{0}});
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    app.advance(PLAYED_MS);
    app.handle_events();
    REQUIRE_FALSE(AppAccess::entrance(app).has_value());
    CHECK_FALSE(AppAccess::exit(app).has_value());

    // Left, the menu shows at once, its pages and its music too, closing in
    // over the match as it was from its first frame on.
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(menu_of(app).page() == MenuPage::REPLAYS);
    const auto exit_started = [&app] { return AppAccess::exit(app).value().started(); };
    REQUIRE(AppAccess::exit(app).has_value());
    CHECK_FALSE(exit_started());
    CHECK_FALSE(one_colour(AppAccess::exit_picture(app)));
    app.advance(MENU_MADE_MS);
    CHECK(exit_started());
    CHECK(app.draw().has_value());
    CHECK(AppAccess::ui(app).shows(wh::rmlui::PageLayer::MENU));
    CHECK(AppAccess::menu_music_on(app));
    CHECK(AppAccess::heard_match(app) == nullptr);

    app.advance(MENU_MADE_MS + (Porthole::TAKES_MS / 2));
    app.handle_events();
    CHECK(AppAccess::exit(app).has_value());
    CHECK(app.draw().has_value());

    // Closed in, the match is gone.
    app.advance(MENU_MADE_MS + Porthole::TAKES_MS);
    app.handle_events();
    CHECK_FALSE(AppAccess::exit(app).has_value());
    CHECK(app.draw().has_value());
}

TEST_CASE("a match left with Classic chosen, or drawn by the CPU, goes back to the menu as WA's does", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    Settings settings = game.settings();
    const bool cpu = GENERATE(false, true);
    CAPTURE(cpu);
    if (cpu) {
        settings.window.backend = wh::game::DrawBackend::CPU;
    } else {
        settings.window.modern_loading = false;
    }

    App app = on_replays(settings);
    AppAccess::load_match(app,
                          [recording = game.recording(), folder = game.game.folder().root()](
                              const wh::game::MatchLoadSteps& steps) -> std::expected<wh::game::Match, std::string> {
                              return wh::game::Match::load(recording, folder,
                                                           wh::testing::folder_builtin_schemes(folder),
                                                           wh::controls::default_bindings(), steps);
                          },
                          {.replay_row = std::size_t{0}});
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK_FALSE(AppAccess::exit(app).has_value());
    CHECK(app.draw().has_value());
}

TEST_CASE("a match loads on WA's loading screen when the player chooses it, and always when the CPU draws", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    Settings settings = game.settings();
    const bool cpu = GENERATE(false, true);
    CAPTURE(cpu);
    if (cpu) {
        settings.window.backend = wh::game::DrawBackend::CPU;
    } else {
        settings.window.modern_loading = false;
    }

    App app = on_replays(settings);
    AppAccess::load_match(app,
                          [](const wh::game::MatchLoadSteps& steps) -> std::expected<wh::game::Match, std::string> {
                              steps.set_up(1);
                              steps.step();
                              return std::unexpected("the test stops it");
                          },
                          {.replay_row = std::nullopt});
    const auto* loading = std::get_if<LoadingScreen>(&AppAccess::screen(app));
    REQUIRE(loading != nullptr);
    CHECK_FALSE(loading->modern());
    AppAccess::finish_loading(app);
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK_FALSE(AppAccess::entrance(app).has_value());
}

TEST_CASE("nothing pressed while a recording loads reaches the page under it, which keeps a row that didn't load",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::string_view ART_FAILED =
        "2026-07-03 22.34.53 [Offline] 2-UP, 3-UP.WAgame doesn't play: its art doesn't load";
    const GameWithRecordings game;
    App app = on_replays(game.settings());
    const wh::testing::CapturedLogs logs;
    REQUIRE(app.draw().has_value());
    std::promise<void> set_up;
    const std::shared_future<void> may_set_up = set_up.get_future().share();
    AppAccess::load_match(
        app,
        [may_set_up](const wh::game::MatchLoadSteps& steps) -> std::expected<wh::game::Match, std::string> {
            may_set_up.wait();
            steps.set_up(1);
            steps.step();
            return std::unexpected("its art doesn't load");
        },
        {.replay_row = std::size_t{0}});

    // Down would light the second row, the file that isn't a recording, and
    // Enter would try it.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(std::holds_alternative<LoadingScreen>(AppAccess::screen(app)));
    set_up.set_value();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(logged(logs, ART_FAILED) == 1);

    // The first row is lit still, and Enter on it says again why it doesn't
    // play, with no loading: the list wasn't read again while it loaded.
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "broken.WAgame doesn't play") == 0);
    CHECK(logged(logs, ART_FAILED) == 1);
}

TEST_CASE("a match that doesn't load after it is set up goes back to the menu it started from, and a toast says why",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(game.settings());
    const wh::testing::CapturedLogs logs;
    AppAccess::load_match(app,
                          [](const wh::game::MatchLoadSteps& steps) -> std::expected<wh::game::Match, std::string> {
                              steps.set_up(1);
                              steps.step();
                              return std::unexpected("its art doesn't load");
                          },
                          {.replay_row = std::size_t{0}});
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::REPLAYS);
    CHECK(AppAccess::ui(app).shows(wh::rmlui::PageLayer::MENU));
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "2026-07-03 22.34.53 [Offline] 2-UP, 3-UP.WAgame doesn't play: its art doesn't load") == 1);
    CHECK(app.draw().has_value());

    // A match of Match setup's says it doesn't start.
    AppAccess::load_match(app,
                          [](const wh::game::MatchLoadSteps& /*steps*/) -> std::expected<wh::game::Match, std::string> {
                              return std::unexpected("its land doesn't read");
                          },
                          {.replay_row = std::nullopt});
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(logged(logs, "the match doesn't start: its land doesn't read") == 1);
    // The Please wait box goes with its loading.
    CHECK_FALSE(AppAccess::ui(app).shows(wh::rmlui::PageLayer::DIALOG));
}

TEST_CASE("a recording too old to play has no PLAY REPLAY on its card, and its row says why it doesn't play", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    std::filesystem::copy_file(
        WH_PROTOCOL_DATASET_DIR "/offline-logic0.WAgame",
        game.game.folder().root() / "User" / "Games" / "2026-07-04 10.00.00 [Offline] Team Red, Team Blue.WAgame");
    App app = on_replays(game.settings());
    const wh::testing::CapturedLogs logs;

    // The newest row is the old recording, and Enter on it says why it
    // doesn't play.
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs,
                 "2026-07-04 10.00.00 [Offline] Team Red, Team Blue.WAgame doesn't play: it's from an older "
                 "WA (logic version 0)") == 1);

    // Its card has no button: Right keeps the focus on the row, and Down
    // goes on to the next, which plays.
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
}

TEST_CASE(
    "F5 on Match setup starts a match of its teams, which holds the mouse, and Escape goes back to Match setup "
    "with them",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Two seconds of the app's time: the match's first steps.
    constexpr std::uint64_t PLAYED_MS = 2000;

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    App app = hidden_app(game.settings());
    to_match_setup(app);

    // Without two teams a toast says why the match doesn't start.
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(AppAccess::toast(app).shown());
    CHECK_FALSE(mouse_held());

    add_two_teams(app);
    const wh::game::Match& match = start_match(app);
    CHECK(mouse_held());
    for (std::uint64_t now = 0; now <= PLAYED_MS; now += FrameClock::FRAME_MS) {
        app.advance(now);
    }

    CHECK(match.steps() > 0);
    CHECK(app.draw().has_value());

    escape_match(app, PLAYED_MS + FrameClock::FRAME_MS);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(menu_of(app).page() == MenuPage::MATCH_SETUP);
    CHECK(menu_of(app).choices().teams.teams().size() == 2);
    CHECK_FALSE(mouse_held());
    CHECK(app.draw().has_value());
}

TEST_CASE("the look a match's keys left is kept for the next match, as WA saves its options after one", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // A second of the app's time: the match is under way.
    constexpr std::uint64_t PLAYED_MS = 1000;

    const GameWithRecordings game;
    App app = ready_to_start(game, game.settings());
    REQUIRE(app.settings().match == wh::game::MatchLook{});
    static_cast<void>(start_match(app));
    std::uint64_t now = 0;
    const auto frame = [&] {
        app.handle_events();
        app.advance(now);
        now += FrameClock::FRAME_MS;
    };

    while (now <= PLAYED_MS) {
        frame();
    }

    // Insert: from the most detail to none. Shift+Delete: the energy bars
    // slide out.
    push_key(SDL_SCANCODE_INSERT, SDLK_INSERT, true);
    frame();
    push_key(SDL_SCANCODE_INSERT, SDLK_INSERT, false);
    push_key(SDL_SCANCODE_LSHIFT, SDLK_LSHIFT, true);
    push_key(SDL_SCANCODE_DELETE, SDLK_DELETE, true);
    frame();
    push_key(SDL_SCANCODE_DELETE, SDLK_DELETE, false);
    push_key(SDL_SCANCODE_LSHIFT, SDLK_LSHIFT, false);
    frame();

    escape_match(app, now);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(app.settings().match ==
          wh::game::MatchLook{.detail = 0, .see_through_tags = false, .replay_info = true, .energy_bars = false});
    CHECK(app.take_settings_changed());
}

TEST_CASE("the look a match's keys left is kept as the app quits or its window closes during it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // A second of the app's time: the match is under way.
    constexpr std::uint64_t PLAYED_MS = 1000;

    const SDL_EventType stop = GENERATE(SDL_EVENT_QUIT, SDL_EVENT_WINDOW_CLOSE_REQUESTED);
    const GameWithRecordings game;
    App app = ready_to_start(game, game.settings());
    REQUIRE(app.settings().match == wh::game::MatchLook{});
    static_cast<void>(start_match(app));
    std::uint64_t now = 0;
    const auto frame = [&] {
        app.handle_events();
        app.advance(now);
        now += FrameClock::FRAME_MS;
    };

    while (now <= PLAYED_MS) {
        frame();
    }

    // Insert: from the most detail to none.
    push_key(SDL_SCANCODE_INSERT, SDLK_INSERT, true);
    frame();
    push_key(SDL_SCANCODE_INSERT, SDLK_INSERT, false);
    frame();

    push(stop);
    app.handle_events();
    CHECK_FALSE(app.running());
    CHECK(app.settings().match.detail == 0);
    CHECK(app.take_settings_changed());
}

namespace {

// A local match of two teams on the map of `seed`, the scheme's defaults.
wh::game::LocalChoices two_team_match(std::uint32_t seed) {
    wh::game::LocalChoices choices{.scheme = wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()),
                                   .teams = {},
                                   .map = wh::game::seeded_map(seed),
                                   .rolling_seed = seed};
    for (std::int8_t team = 0; team < 2; ++team) {
        wh::assets::Team saved;
        saved.name = wh::assets::make_team_name(std::format("Team {}", team));
        REQUIRE(choices.teams.add(saved, team));
    }

    return choices;
}

// How many recordings of offline matches between `teams` the game folder's
// User\Games holds.
std::size_t saved_matches(const GameWithRecordings& game, std::string_view teams) {
    const std::string tail = std::format("[Offline] {}.WAgame", teams);
    std::size_t count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(game.game.folder().root() / "User" / "Games")) {
        if (entry.path().filename().string().ends_with(tail)) {
            ++count;
        }
    }

    return count;
}

}  // namespace

TEST_CASE("a match played here goes back to Match setup at its round's end", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint32_t MAP_SEED = 1234;
    // The steps down from the made-up built-in's round time
    // (wh::assets::test::MADE_ROUND_TIME) to none.
    constexpr int NO_ROUND_TIME = 4;
    constexpr int ROUND_ENDS = 2;
    constexpr std::uint64_t MOST_TIME_MS = 60ULL * 1000;
    constexpr std::uint64_t BIG_STEP_MS = FrameClock::MOST_GAP_MS / FrameClock::FRAME_MS * FrameClock::FRAME_MS;

    // No round time, and a sudden death that ends the round: it ends within
    // the first turn, some seconds of the app's time in.
    const GameWithRecordings game;
    wh::game::LocalChoices choices = two_team_match(MAP_SEED);

    for (int step = 0; step < NO_ROUND_TIME; ++step) {
        choices.scheme.step_quick_option(QuickOption::ROUND_TIME, StepWay::DOWN, StepEnds::STOP);
    }

    for (int step = 0; step < ROUND_ENDS; ++step) {
        choices.scheme.step_rule(SchemeRule::SUDDEN_DEATH, StepWay::DOWN, StepEnds::STOP);
    }

    REQUIRE(choices.scheme.quick_option(QuickOption::ROUND_TIME) == 0);
    REQUIRE(choices.scheme.bytes()[std::to_underlying(SchemeOption::SUDDEN_DEATH)] == 0);
    auto app =
        App::create({.settings = game.settings(),
                     .game_folder = game.game.folder().root(),
                     .visibility = Visibility::HIDDEN,
                     .match = wh::game::Match::start(choices, game.game.folder().root(),
                                                     wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                                     wh::controls::default_bindings())
                                  .value()});
    REQUIRE(app.has_value());
    const wh::game::Match& match = std::get<MatchScreen>(AppAccess::screen(*app)).match();
    for (std::uint64_t now = 0; now <= MOST_TIME_MS && !match.end(); now += BIG_STEP_MS) {
        app->advance(now);
    }

    REQUIRE(match.end() == wh::game::MatchEnd::ROUND_ENDED);
    REQUIRE(saved_matches(game, "Team 0, Team 1") == 0);
    app->handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(*app)));
    CHECK(menu_of(*app).page() == MenuPage::MATCH_SETUP);
    CHECK_FALSE(AppAccess::toast(*app).shown());
    CHECK_FALSE(mouse_held());
    // Left, the match's recording is saved.
    CHECK(saved_matches(game, "Team 0, Team 1") == 1);
}

TEST_CASE("a match played here is saved as the app quits or its window closes during it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const SDL_EventType stop = GENERATE(SDL_EVENT_QUIT, SDL_EVENT_WINDOW_CLOSE_REQUESTED);
    const GameWithRecordings game;
    App app = ready_to_start(game, game.settings());
    std::ignore = start_match(app);
    app.advance(0);
    REQUIRE(saved_matches(game, "1-UP, 2-UP") == 0);
    push(stop);
    app.handle_events();
    CHECK_FALSE(app.running());
    CHECK(saved_matches(game, "1-UP, 2-UP") == 1);
    CHECK_FALSE(AppAccess::toast(app).shown());
}

TEST_CASE("a match played here whose recording can't be saved says so in a toast as it is left", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    // A file where the recordings' folder would be.
    const std::filesystem::path games = game.game.folder().root() / "User" / "Games";
    std::filesystem::remove_all(games);
    std::ofstream(games) << "not a folder";
    App app = ready_to_start(game, game.settings());
    std::ignore = start_match(app);
    app.advance(0);
    const wh::testing::CapturedLogs logs;
    push(SDL_EVENT_QUIT);
    app.handle_events();
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the match's recording isn't saved: ") == 1);
}

TEST_CASE(
    "a match played here that reaches a step the sim doesn't do goes back to Match setup, and a toast says it "
    "stopped",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    // The set-up's archive without the sprites, whose timings the sim's
    // animations run on; the shown match draws from another.
    game.game.archive("DATA\\Gfx\\Gfx.dir", wh::match_setup::test::gfx_records());
    App app = ready_to_start(game, game.settings());
    std::ignore = start_match(app);
    const wh::testing::CapturedLogs logs;
    app.advance(0);
    app.advance(FrameClock::FRAME_MS);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(menu_of(app).page() == MenuPage::MATCH_SETUP);
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the match stops at step 1: ") == 1);
}

TEST_CASE("a gamepad's START leaves a match played here for Match setup, and its B is the game's", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GamepadsInBackground background;
    const GameWithRecordings game;
    App app = ready_to_start(game, game.settings());
    std::ignore = start_match(app);
    VirtualGamepad gamepad;
    app.handle_events();
    std::uint64_t now = 0;
    app.advance(now);

    // B leaves a recording, but here the match has it.
    gamepad.press(SDL_GAMEPAD_BUTTON_EAST, true);
    gamepad.press(SDL_GAMEPAD_BUTTON_EAST, false);
    app.handle_events();
    app.advance(now += FrameClock::FRAME_MS);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));

    // START opens the game's Escape menu, whose Quit leaves the match.
    leave_through_menu(app, now + FrameClock::FRAME_MS,
                       [&](bool down) { gamepad.press(SDL_GAMEPAD_BUTTON_START, down); });
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(menu_of(app).page() == MenuPage::MATCH_SETUP);
}

TEST_CASE("the volume the Escape menu's slider sets is the game volume the settings keep", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Not where the pointer first presses the slider.
    constexpr int SOME_VOLUME = 70;
    constexpr float PAST_THE_TOP = -1000.0F;
    constexpr float PAST_THE_ENDS = 2000.0F;
    constexpr float STEP = 2.0F;
    constexpr int MOST_STEPS = 500;

    const GameWithRecordings game;
    Settings settings = game.settings();
    settings.sound.game_volume = SOME_VOLUME;
    App app = ready_to_start(game, settings);
    std::ignore = start_match(app);
    std::uint64_t now = 0;
    const auto frame = [&] {
        app.handle_events();
        app.advance(now);
        app.handle_events();
        now += FrameClock::FRAME_MS;
    };
    const auto shown = [&] { return std::get<MatchScreen>(AppAccess::screen(app)).match().escape_menu(); };
    const auto volume = [&] { return app.settings().sound.game_volume; };

    push_key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE, true);
    frame();
    push_key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE, false);
    frame();
    REQUIRE(shown() == wh::game::EscapeMenuShown::MENU);
    REQUIRE(volume() == SOME_VOLUME);
    // Down the menu a step a frame, pressing, each confirmation closed
    // again, until a press on the slider sets the volume.
    push_motion(0.0F, PAST_THE_TOP);
    frame();
    for (int step = 0; step < MOST_STEPS && volume() == SOME_VOLUME; ++step) {
        push_motion(0.0F, STEP);
        push_button(true);
        frame();
        push_button(false);
        frame();
        restore_windows();
        if (shown() == wh::game::EscapeMenuShown::CONFIRMATION) {
            push_key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE, true);
            frame();
            push_key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE, false);
            frame();
        }
    }

    REQUIRE(volume() != SOME_VOLUME);
    // Held and dragged to its ends: silence, then the full volume.
    push_button(true);
    frame();
    push_motion(-PAST_THE_ENDS, 0.0F);
    frame();
    CHECK(volume() == 0);
    push_motion(2.0F * PAST_THE_ENDS, 0.0F);
    frame();
    CHECK(volume() == wh::sound::FULL_VOLUME);
    push_button(false);
    frame();
}

TEST_CASE("a match played here goes by the settings' controls: the pause menu on a button of the player's", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GamepadsInBackground background;
    const GameWithRecordings game;
    // LB, which the defaults give to the next worm, asks for the pause menu.
    Settings settings = game.settings();
    settings.controls.bindings.bind(wh::controls::Action::NEXT_WORM, {{.control = Key::TAB}});
    settings.controls.bindings.bind(wh::controls::Action::PAUSE_MENU,
                                    {{.control = Key::ESCAPE}, {.control = GamepadButton::LEFT_SHOULDER}});
    App app = ready_to_start(game, settings);
    std::ignore = start_match(app);
    VirtualGamepad gamepad;
    app.handle_events();
    std::uint64_t now = 0;
    app.advance(now);

    // LB opens the game's Escape menu, whose Quit leaves the match.
    leave_through_menu(app, now + FrameClock::FRAME_MS,
                       [&](bool down) { gamepad.press(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, down); });
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(menu_of(app).page() == MenuPage::MATCH_SETUP);
}

TEST_CASE("the mouse's moves and the text a recording took don't reach the match started after it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr float MOVED = 40.0F;

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    App app = on_replays(game.settings());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    push_motion(MOVED, MOVED);
    push_text("x");
    app.handle_events();
    REQUIRE(AppAccess::game_input(app).devices().motion().dx != 0);

    // Back on the Replays page, and on to Match setup from the Game page.
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(menu_of(app).page() == MenuPage::REPLAYS);
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_PAGEUP, SDLK_PAGEUP);
    app.handle_events();
    REQUIRE(menu_of(app).page() == MenuPage::GAME);
    to_match_setup(app);
    add_two_teams(app);
    std::ignore = start_match(app);
    CHECK(AppAccess::game_input(app).devices().motion() == wh::controls::PointerMotion{});
    wh::controls::Devices devices = AppAccess::game_input(app).devices();
    CHECK_FALSE(devices.next_character().has_value());
}

TEST_CASE("without the game's folder Match setup's match doesn't start, and a toast says where to choose it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app(Settings{});
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::MATCH_SETUP);
    const wh::testing::CapturedLogs logs;
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the match doesn't start: choose Worms Armageddon's folder in Settings") == 1);
}

namespace {

// A key pressed on the app, which handles it and draws the frame after.
void key_on(App& app, SDL_Scancode scancode, SDL_Keycode keycode) {
    press(scancode, keycode);
    app.handle_events();
    REQUIRE(app.draw().has_value());
}

// A frame with no input: the app handles the events and draws.
void next_frame(App& app) {
    app.handle_events();
    REQUIRE(app.draw().has_value());
}

// The game folder's scheme files, by name and bytes.
std::vector<std::pair<std::string, std::vector<std::uint8_t>>> scheme_files(const GameWithRecordings& game) {
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> files;
    for (const wh::game::UserScheme& file : wh::game::read_user_schemes(game.game.folder().root())) {
        REQUIRE(file.scheme.has_value());
        const auto bytes = file.scheme->bytes();
        files.emplace_back(file.file, std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    }

    return files;
}

// On Match setup with its scheme lit, SAVE AS pressed, with `name` typed in
// its window and Enter pressed on it.
void save_as_from_scheme(App& app, const char* name) {
    // Down from the scheme through its quick options, Weapons and All rules
    // to SAVE AS, where Enter opens the window with the focus in its box.
    for (int row = 0; row < 9; ++row) {
        key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    push_text(name);
    app.handle_events();
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
}

// The same from the app's first page.
void save_as_typed(App& app, const char* name) {
    to_match_setup(app);
    save_as_from_scheme(app, name);
}

// DELETE, beside SAVE AS, pressed, and DELETE in its window, right of
// CANCEL, pressed.
void delete_on_match_setup(App& app) {
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
}

}  // namespace

TEST_CASE(
    "Match setup's SAVE AS saves the scheme in the game's Schemes folder, asks before saving over it, and DELETE "
    "takes the file away",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = hidden_app(game.settings());
    const wh::testing::CapturedLogs logs;
    save_as_typed(app, "Mine");
    const auto bytes = menu_of(app).choices().scheme.bytes();
    const std::vector<std::uint8_t> intermediate(bytes.begin(), bytes.end());
    CHECK(scheme_files(game) == std::vector{std::pair(std::string("Mine"), intermediate)});
    CHECK(logged(logs, "saved the scheme Mine") == 1);
    CHECK(menu_of(app).choices().scheme.name() == "Mine");
    CHECK_FALSE(AppAccess::toast(app).shown());

    // The window closed on SAVE AS: Enter opens it again, on the file's
    // name, which is saved already. The window asks, and a second SAVE
    // saves over it.
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "saved the scheme Mine") == 1);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "saved the scheme Mine") == 2);
    CHECK(scheme_files(game).size() == 1);

    // DELETE beside it asks, on CANCEL; DELETE takes the file away.
    delete_on_match_setup(app);
    CHECK(scheme_files(game).empty());
    CHECK(logged(logs, "deleted the scheme Mine") == 1);
    CHECK(menu_of(app).choices().scheme.name() == "[ User defined ]");
    CHECK_FALSE(AppAccess::toast(app).shown());
}

TEST_CASE("without the game's folder SAVE AS saves nothing, and a toast says where to choose it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app(Settings{});
    const wh::testing::CapturedLogs logs;
    save_as_typed(app, "Mine");
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the scheme Mine isn't saved: choose Worms Armageddon's folder in Settings") == 1);
    CHECK(menu_of(app).choices().scheme.name() == "Intermediate");
}

TEST_CASE("a scheme that can't be saved keeps its window open, and a toast says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    // A folder where the new file is written first.
    std::filesystem::create_directories(game.game.folder().root() / "User" / "Schemes" / "Mine.wsc.new" / "in the way");
    App app = hidden_app(game.settings());
    const wh::testing::CapturedLogs logs;
    save_as_typed(app, "Mine");
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the scheme Mine isn't saved: User\\Schemes\\Mine.wsc ") == 1);
    CHECK(scheme_files(game).empty());
    CHECK(menu_of(app).choices().scheme.name() == "Intermediate");
    CHECK_FALSE(menu_of(app).choices().scheme.file().has_value());

    // The window stays, the focus in its box: Enter asks again.
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "the scheme Mine isn't saved: User\\Schemes\\Mine.wsc ") == 2);
}

TEST_CASE("a scheme file that can't be deleted stays the scheme's, and a toast says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = hidden_app(game.settings());
    const wh::testing::CapturedLogs logs;
    save_as_typed(app, "Mine");
    REQUIRE(scheme_files(game).size() == 1);
    // Gone behind the app's back, the file can't be deleted.
    REQUIRE(std::filesystem::remove(game.game.folder().root() / "User" / "Schemes" / "Mine.wsc"));

    delete_on_match_setup(app);
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the scheme Mine isn't deleted: ") == 1);
    CHECK(menu_of(app).choices().scheme.name() == "Mine");
    CHECK(menu_of(app).choices().scheme.file() == "Mine");

    // The focus is back on DELETE, which asks again.
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "the scheme Mine isn't deleted: ") == 2);
}

TEST_CASE("a scheme whose WORMHEAD rules can't be written is saved without them, and a toast says so", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    const std::filesystem::path schemes = game.game.folder().root() / "User" / "Schemes";
    // A scheme with a WORMHEAD rule to step to, and a folder where the new
    // file of rules is written first.
    wh::game::MatchScheme simultaneous(wh::assets::test::made_builtin_schemes());
    simultaneous.set_wormhead_rules({.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS});
    REQUIRE(wh::game::save_user_scheme(game.game.folder().root(), "Sim", simultaneous).has_value());
    std::filesystem::create_directories(schemes / "Simple.wscx.new" / "in the way");
    App app = hidden_app(game.settings());
    const wh::testing::CapturedLogs logs;
    to_match_setup(app);
    // Down from Intermediate: Beginner, then the file.
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    REQUIRE(menu_of(app).choices().scheme.name() == "Sim");

    // The window opens on the file's name, which the letters typed make
    // "Simple".
    save_as_from_scheme(app, "ple");
    CHECK(shown_words(AppAccess::ui(app), "toast", "toast-heading") == "This scheme's WORMHEAD rules aren't saved");
    CHECK(logged(logs, "the scheme Simple is saved, its WORMHEAD rules aren't: User\\Schemes\\Simple.wscx ") == 1);
    CHECK(logged(logs, "the scheme Simple isn't saved: ") == 0);
    CHECK(std::filesystem::is_regular_file(schemes / "Simple.wsc"));
    CHECK_FALSE(std::filesystem::exists(schemes / "Simple.wscx"));

    // The scheme is the file's now, as after any save, and keeps the rules
    // the player gave it.
    CHECK(menu_of(app).choices().scheme.name() == "Simple");
    CHECK(menu_of(app).choices().scheme.file() == "Simple");
    CHECK(menu_of(app).choices().scheme.wormhead_rules().turn_mode == wh::assets::WormheadTurnMode::SIMULTANEOUS);
}

TEST_CASE("a scheme deleted without its WORMHEAD rules file is gone all the same, and a toast says what stays",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    const std::filesystem::path schemes = game.game.folder().root() / "User" / "Schemes";
    App app = hidden_app(game.settings());
    const wh::testing::CapturedLogs logs;
    save_as_typed(app, "Mine");
    REQUIRE(scheme_files(game).size() == 1);
    // A folder of the rules file's name can't be taken away as a file.
    std::filesystem::create_directories(schemes / "Mine.wscx");

    delete_on_match_setup(app);
    CHECK(shown_words(AppAccess::ui(app), "toast", "toast-heading") == "This scheme's WORMHEAD rules aren't deleted");
    CHECK(logged(logs, "the scheme Mine is deleted, its WORMHEAD rules aren't: User\\Schemes\\Mine.wscx ") == 1);
    CHECK(logged(logs, "the scheme Mine isn't deleted: ") == 0);
    CHECK_FALSE(std::filesystem::exists(schemes / "Mine.wsc"));
    CHECK(std::filesystem::is_directory(schemes / "Mine.wscx"));

    // The scheme is no file's any more, so DELETE has nothing to ask about.
    CHECK(menu_of(app).choices().scheme.name() == "[ User defined ]");
    CHECK_FALSE(menu_of(app).choices().scheme.file().has_value());
}

TEST_CASE("without the game's folder Match setup's scheme stays put, as the built-ins come from the game", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app(Settings{});
    to_match_setup(app);
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    CHECK(menu_of(app).choices().scheme.name() == "Intermediate");
    CHECK_FALSE(AppAccess::toast(app).shown());
}

TEST_CASE("Match setup's scheme steps through the game folder's scheme files, and a toast says which can't be used",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    const std::filesystem::path schemes = game.game.folder().root() / "User" / "Schemes";
    std::filesystem::create_directories(schemes);
    std::ofstream(schemes / "Broken.wsc") << "not a scheme";
    REQUIRE(wh::game::save_user_scheme(game.game.folder().root(), "Mine",
                                       wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()))
                .has_value());
    App app = hidden_app(game.settings());
    to_match_setup(app);
    const wh::testing::CapturedLogs logs;

    // Down from Intermediate: Beginner, then the last file, then the one
    // before it, which can't be read, passed over to the last built-in.
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    CHECK(menu_of(app).choices().scheme.name() == "Beginner");
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    CHECK(menu_of(app).choices().scheme.name() == "Mine");
    CHECK_FALSE(AppAccess::toast(app).shown());
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    CHECK(menu_of(app).choices().scheme.name() == "Blast Zone");
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the scheme Broken is passed over: ") == 1);
}

TEST_CASE(
    "Match setup's WORMHEAD Turn mode saves and reloads through .wscx, clears .wscx when reset to Sequential, and "
    "blocks local PLAY when Simultaneous",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    const std::filesystem::path schemes = game.game.folder().root() / "User" / "Schemes";
    App app = hidden_app(game.settings());
    const wh::testing::CapturedLogs logs;
    to_match_setup(app);

    // Open All rules, press Q to wrap to the WORMHEAD tab, whose first row is
    // Turn mode, and step it to Simultaneous.
    for (int row = 0; row < 8; ++row) {
        key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    }
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    REQUIRE(menu_of(app).page() == MenuPage::SCHEME_RULES);
    key_on(app, SDL_SCANCODE_Q, SDLK_Q);
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    CHECK(menu_of(app).choices().scheme.wormhead_rules().turn_mode == wh::assets::WormheadTurnMode::SIMULTANEOUS);
    CHECK(menu_of(app).choices().scheme.name() == "[ User defined ]");

    // Back to Match setup and save as "Sim".
    key_on(app, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    REQUIRE(menu_of(app).page() == MenuPage::MATCH_SETUP);

    // Local PLAY refuses Simultaneous turns and stays on Match setup.
    key_on(app, SDL_SCANCODE_F5, SDLK_F5);
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(menu_of(app).page() == MenuPage::MATCH_SETUP);
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the match doesn't start: simultaneous turns are only for online WORMHEAD lobbies.") == 1);

    // Down from All rules to SAVE AS, save as "Sim".
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    push_text("Sim");
    app.handle_events();
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "saved the scheme Sim") == 1);
    CHECK(std::filesystem::exists(schemes / "Sim.wsc"));
    CHECK(std::filesystem::exists(schemes / "Sim.wscx"));

    // Step to a built-in scheme (resets Turn mode to Sequential), then step
    // back to "Sim" (reloads Simultaneous from Sim.wscx).
    for (int row = 0; row < 9; ++row) {
        key_on(app, SDL_SCANCODE_UP, SDLK_UP);
    }
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    CHECK(menu_of(app).choices().scheme.name() == "Beginner");
    CHECK(menu_of(app).choices().scheme.wormhead_rules().turn_mode == wh::assets::WormheadTurnMode::SEQUENTIAL);
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    CHECK(menu_of(app).choices().scheme.name() == "Sim");
    CHECK(menu_of(app).choices().scheme.wormhead_rules().turn_mode == wh::assets::WormheadTurnMode::SIMULTANEOUS);

    // Switch Turn mode back to Sequential and overwrite "Sim": .wscx goes.
    for (int row = 0; row < 8; ++row) {
        key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    }
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    REQUIRE(menu_of(app).page() == MenuPage::SCHEME_RULES);
    key_on(app, SDL_SCANCODE_Q, SDLK_Q);
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    CHECK(menu_of(app).choices().scheme.wormhead_rules().turn_mode == wh::assets::WormheadTurnMode::SEQUENTIAL);
    key_on(app, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    REQUIRE(menu_of(app).page() == MenuPage::MATCH_SETUP);
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    push_text("Sim");
    app.handle_events();
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "saved the scheme Sim") == 2);
    CHECK(std::filesystem::exists(schemes / "Sim.wsc"));
    CHECK_FALSE(std::filesystem::exists(schemes / "Sim.wscx"));

    // Set both rules the tab offers, save as "FullRules", step away and back,
    // and verify the .wscx round-trip.
    key_on(app, SDL_SCANCODE_UP, SDLK_UP);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    REQUIRE(menu_of(app).page() == MenuPage::SCHEME_RULES);
    key_on(app, SDL_SCANCODE_Q, SDLK_Q);
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);  // Turn mode -> Simultaneous
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);  // Turn end -> Immediate

    const wh::assets::WormheadRules expected_full{.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS,
                                                  .turn_end = wh::assets::WormheadTurnEndPolicy::IMMEDIATE};
    REQUIRE(menu_of(app).choices().scheme.wormhead_rules() == expected_full);

    key_on(app, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    REQUIRE(menu_of(app).page() == MenuPage::MATCH_SETUP);
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    push_text("FullRules");
    app.handle_events();
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "saved the scheme FullRules") == 1);
    CHECK(std::filesystem::exists(schemes / "FullRules.wsc"));
    CHECK(std::filesystem::exists(schemes / "FullRules.wscx"));

    for (int row = 0; row < 9; ++row) {
        key_on(app, SDL_SCANCODE_UP, SDLK_UP);
    }
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    CHECK(menu_of(app).choices().scheme.name() == "Sim");
    CHECK(menu_of(app).choices().scheme.wormhead_rules() == wh::assets::WormheadRules{});
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    CHECK(menu_of(app).choices().scheme.name() == "FullRules");
    CHECK(menu_of(app).choices().scheme.wormhead_rules() == expected_full);
}

TEST_CASE("a recording that doesn't play stays on the Replays page, and a toast says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(game.settings());
    const wh::testing::CapturedLogs logs;

    // The second row is the file that isn't a recording.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::REPLAYS);
    CHECK(std::ranges::any_of(logs.warnings(), [](const wh::testing::Logged& warning) {
        return warning.text.starts_with("broken.WAgame doesn't play: ");
    }));
    CHECK(app.draw().has_value());
    CHECK(AppAccess::toast(app).shown());

    // The toast's time runs out over the page.
    app.advance(0);
    app.advance(wh::app::Toast::SHOWN_MS);
    CHECK_FALSE(AppAccess::toast(app).shown());
    CHECK(app.draw().has_value());

    // Pressed again, the row isn't set up again, and the toast says why again.
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "broken.WAgame doesn't play: ") == 1);
    CHECK(app.draw().has_value());

    // The first still plays.
    press(SDL_SCANCODE_UP, SDLK_UP);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
}

TEST_CASE("Enter held on a recording that doesn't play sets it up once", "[app]") {
    constexpr int REPEATS = 5;

    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(game.settings());
    const wh::testing::CapturedLogs logs;

    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    hold_enter(REPEATS);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(logged(logs, "broken.WAgame doesn't play: ") == 1);

    // Its repeats in the frames after it.
    hold_enter(REPEATS);
    app.handle_events();
    push_key(SDL_SCANCODE_RETURN, SDLK_RETURN, false);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(logged(logs, "broken.WAgame doesn't play: ") == 1);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));

    // The list read again tries it again.
    press(SDL_SCANCODE_PAGEUP, SDLK_PAGEUP);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(logged(logs, "broken.WAgame doesn't play: ") == 2);
}

TEST_CASE("two Enters in one frame on a recording that plays load it once", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(game.settings());
    const wh::testing::CapturedLogs logs;

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    CHECK(logged(logs, "playing ") == 1);
    CHECK(logged(logs, "a match of logic version ") == 1);
    CHECK_FALSE(app.failure());
}

TEST_CASE("the scheme and the teams Match setup chose are kept through a replay played", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    App app = hidden_app(game.settings());
    REQUIRE(app.draw().has_value());
    const auto menu = [&app]() -> const MenuScreen& { return std::get<MenuScreen>(AppAccess::screen(app)); };
    // Enter presses the Game page's PLAY, and Left steps the scheme down.
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(menu().page() == MenuPage::MATCH_SETUP);
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_LEFT, SDLK_LEFT);
    app.handle_events();
    REQUIRE(menu().choices().scheme.name() == "Beginner");

    // E goes to the Teams window's Add a team, whose page lists the saved
    // teams with the first lit, which Enter adds.
    press(SDL_SCANCODE_E, SDLK_E);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(menu().page() == MenuPage::ADD_TEAM);
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(menu().page() == MenuPage::MATCH_SETUP);
    REQUIRE(menu().choices().teams.teams().size() == 1);
    REQUIRE(app.draw().has_value());

    // The next tab is Replays, where the recording plays.
    press(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    app.handle_events();
    REQUIRE(menu().page() == MenuPage::REPLAYS);
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(menu().choices().scheme.name() == "Beginner");
    REQUIRE(menu().choices().teams.teams().size() == 1);
    CHECK(menu().choices().teams.teams()[0].store_index == 1);
}

namespace {

// Whether `shown` was logged `times` once the app's frames went on until it
// was, as a map is built on a thread.
bool shown_after_frames(App& app, const wh::testing::CapturedLogs& logs, std::size_t times,
                        std::string_view shown = "the match model shows the map") {
    constexpr int MOST_FRAMES = 30'000;
    std::uint64_t now_ms = 0;
    for (int frame = 0; frame < MOST_FRAMES && logged(logs, shown) < times; ++frame) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        app.advance(now_ms += 1);
    }

    return logged(logs, shown) == times;
}

}  // namespace

// Two tests, each quick: the maps are slow to build.
TEST_CASE("Match setup shows the match's random map once it's built, and New random map rolls another", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    const wh::testing::CapturedLogs logs;
    App app = hidden_app(game.settings());
    REQUIRE(app.draw().has_value());
    const auto menu = [&app]() -> const MenuScreen& { return std::get<MenuScreen>(AppAccess::screen(app)); };

    // Shown, the page rolls the match's map, blank until it's built.
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(menu().page() == MenuPage::MATCH_SETUP);
    const auto first = menu().choices().map;
    REQUIRE(first.has_value());
    CHECK(logged(logs, "the match model has no map to show") == 1);
    CHECK(shown_after_frames(app, logs, 1));

    // Left of the scheme is the Map window, whose New random map rolls
    // another; the map before shows until it's built.
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_Q, SDLK_Q);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(menu().choices().map.has_value());
    CHECK(menu().choices().map != first);
    CHECK(logged(logs, "the match model has no map to show") == 1);
    CHECK(shown_after_frames(app, logs, 2));
}

namespace {

// An app on Match setup's Map editor, opened from under New random map and
// Map library in the Map window left of the scheme once the match's map was
// shown.
struct OnMapEditor {
    OnMapEditor() {
        REQUIRE(app.draw().has_value());
        press(SDL_SCANCODE_RETURN, SDLK_RETURN);
        app.handle_events();
        REQUIRE(menu().page() == MenuPage::MATCH_SETUP);
        CHECK(shown_after_frames(app, logs, 1));

        REQUIRE(app.draw().has_value());
        press(SDL_SCANCODE_Q, SDLK_Q);
        app.handle_events();
        REQUIRE(app.draw().has_value());
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
        press(SDL_SCANCODE_RETURN, SDLK_RETURN);
        app.handle_events();
        REQUIRE(menu().page() == MenuPage::MAP_EDITOR);
    }

    [[nodiscard]] const MenuScreen& menu() const { return std::get<MenuScreen>(AppAccess::screen(app)); }

    // Whether the editor showed its map `times`, once the frames went on.
    bool edited_after_frames(std::size_t times) {
        return shown_after_frames(app, logs, times, "the mapedit model shows the map");
    }

    // The shape's step, which rolls a new map.
    void step_shape() {
        REQUIRE(app.draw().has_value());
        press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
        app.handle_events();
    }

    // Back to Match setup.
    void back() {
        REQUIRE(app.draw().has_value());
        press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
        app.handle_events();
        REQUIRE(menu().page() == MenuPage::MATCH_SETUP);
    }

    const GameWithRecordings game;
    const wh::testing::CapturedLogs logs;
    App app = hidden_app(game.settings());
};

}  // namespace

TEST_CASE("Match setup's Map editor builds the match's map again, its shape's step rolls another, and so once more",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The editor shows the match's picture at once, while the map as a
    // generated map is built again, and its shape's step rolls a new one.
    OnMapEditor editor;
    App& app = editor.app;
    const wh::testing::CapturedLogs& logs = editor.logs;
    REQUIRE(editor.menu().map_edit().has_value());
    const wh::assets::MapHeader opened = editor.menu().map_edit().value().map();
    CHECK(logged(logs, "the mapedit model shows the map") == 1);
    CHECK(editor.edited_after_frames(2));
    editor.step_shape();
    CHECK(editor.menu().map_edit().value().map().seed != opened.seed);
    CHECK(editor.edited_after_frames(3));
    CHECK(logged(logs, "the mapedit model has no map to show") == 0);

    // Back finds the match's map still built, and shows it at once.
    editor.back();
    CHECK(logged(logs, "the match model shows the map") == 2);
    CHECK(logged(logs, "the match model has no map to show") == 1);

    // Opened again, the editor rolls a new map once more.
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(editor.menu().page() == MenuPage::MAP_EDITOR);
    CHECK(logged(logs, "the mapedit model shows the map") == 4);
    CHECK(editor.edited_after_frames(5));
}

namespace {

// The Map editor's rows under its map.
enum class FilesRow : std::uint8_t {
    LOAD,
    IMPORT,
    SAVE
};

// On the Map editor, from the shape down to New objects, left to Load a
// saved map and down to `row`. Enter opens its window.
void open_files_row(OnMapEditor& editor, FilesRow row) {
    for (int down = 0; down < 5; ++down) {
        key_on(editor.app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    key_on(editor.app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    for (int down = 0; down < static_cast<int>(row); ++down) {
        key_on(editor.app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    key_on(editor.app, SDL_SCANCODE_RETURN, SDLK_RETURN);
}

// The game folder's map `name` at the top of SavedLevels, as bytes.
std::vector<std::uint8_t> saved_level(const OnMapEditor& editor, std::string_view name) {
    std::ifstream in(editor.game.game.folder().root() / "User" / "SavedLevels" / name, std::ios::binary);
    std::vector<std::uint8_t> bytes;
    std::ranges::transform(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>(),
                           std::back_inserter(bytes), [](char unit) { return static_cast<std::uint8_t>(unit); });
    return bytes;
}

}  // namespace

TEST_CASE("the Map editor saves its map in SavedLevels, asks before saving over it, loads it back and deletes it",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    OnMapEditor editor;
    App& app = editor.app;
    const wh::testing::CapturedLogs& logs = editor.logs;
    REQUIRE(editor.menu().map_edit().has_value());
    const wh::assets::MapHeader made = editor.menu().map_edit().value().map();

    // Save this map, its name typed: the header, its last word 0.
    open_files_row(editor, FilesRow::SAVE);
    REQUIRE(editor.menu().map_files().kind() == wh::app::MapFilesWindow::Kind::SAVE);
    push_text("Rocks");
    app.handle_events();
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK_FALSE(editor.menu().map_files().kind().has_value());
    CHECK(logged(logs, "saved the map Rocks") == 1);
    wh::assets::MapHeader saved = made;
    saved.reserved = 0;
    const auto header = wh::assets::write_map_header(saved);
    CHECK(saved_level(editor, "Rocks.LEV") == std::vector<std::uint8_t>(header.begin(), header.end()));

    // The focus is back on Save this map, whose window keeps the name: Enter
    // asks first, and Enter again saves over it.
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(editor.menu().map_files().asks_over());
    CHECK(logged(logs, "saved the map Rocks") == 1);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "saved the map Rocks") == 2);
    CHECK_FALSE(editor.menu().map_files().kind().has_value());

    // Another map rolled, Load a saved map lists Rocks.LEV, lit: Enter loads
    // it, and the window closes.
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    editor.step_shape();
    REQUIRE(editor.menu().map_edit().value().map() != saved);
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    open_files_row(editor, FilesRow::LOAD);
    REQUIRE(editor.menu().map_files().kind() == wh::app::MapFilesWindow::Kind::LIST);
    CHECK(editor.menu().map_files().rows().size() == 1);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "loaded the map Rocks.LEV") == 1);
    CHECK(editor.menu().map_edit().value().map() == saved);
    CHECK_FALSE(editor.menu().map_files().kind().has_value());

    // Opened again, X asks to delete the lit map, on CANCEL; DELETE right of
    // it takes the file away, and the list is empty.
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    key_on(app, SDL_SCANCODE_F6, SDLK_F6);
    REQUIRE(editor.menu().map_files().kind() == wh::app::MapFilesWindow::Kind::DELETE);
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "deleted the map Rocks.LEV") == 1);
    CHECK_FALSE(std::filesystem::exists(editor.game.game.folder().root() / "User" / "SavedLevels" / "Rocks.LEV"));
    CHECK(editor.menu().map_files().kind() == wh::app::MapFilesWindow::Kind::LIST);
    CHECK(editor.menu().map_files().rows().empty());

    // Escape closes it; the editor's map stays.
    key_on(app, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    CHECK_FALSE(editor.menu().map_files().kind().has_value());
    CHECK(editor.menu().page() == MenuPage::MAP_EDITOR);
    CHECK_FALSE(AppAccess::toast(app).shown());
}

TEST_CASE("a saved map that can't be loaded keeps the list open, and a toast says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    OnMapEditor editor;
    App& app = editor.app;
    const std::filesystem::path levels = editor.game.game.folder().root() / "User" / "SavedLevels";
    std::filesystem::create_directories(levels);
    std::ofstream(levels / "Short.LEV") << "short";
    const wh::assets::MapHeader made = editor.menu().map_edit().value().map();
    open_files_row(editor, FilesRow::LOAD);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(editor.logs,
                 "the map Short.LEV isn't loaded: User\\SavedLevels\\Short.LEV can't be read: it is cut short") == 1);
    CHECK(editor.menu().map_files().kind() == wh::app::MapFilesWindow::Kind::LIST);
    CHECK(editor.menu().map_edit().value().map() == made);
}

TEST_CASE(
    "the Map editor imports a picture from User\\Import, asking how to fit it, and a toast says why one "
    "isn't",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    OnMapEditor editor;
    App& app = editor.app;
    const std::filesystem::path pictures = editor.game.game.folder().root() / "User" / "Import";
    std::filesystem::create_directories(pictures);
    std::ofstream(pictures / "Junk.tga") << "junk";
    std::array<wh::assets::Rgb, wh::assets::test::PALETTED_BMP_COLOURS> table{};
    table[1] = wh::assets::Rgb{.red = 200, .green = 10, .blue = 10};
    const auto bmp = wh::assets::test::paletted_bmp(4, 2, table, 1, 1);
    std::ofstream(pictures / "Moon.bmp", std::ios::binary)
        .write(reinterpret_cast<const char*>(bmp.data()), static_cast<std::streamsize>(bmp.size()));
    const wh::assets::MapHeader made = editor.menu().map_edit().value().map();

    // Import a picture lists both, the first lit.
    open_files_row(editor, FilesRow::IMPORT);
    REQUIRE(editor.menu().map_files().kind() == wh::app::MapFilesWindow::Kind::IMPORT);
    CHECK(editor.menu().map_files().rows().size() == 2);

    // One that doesn't read keeps the list open, and a toast says why. The
    // frame of the key shows the work under way; the next does it.
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(editor.menu().map_files().work() == wh::app::MapFilesWindow::Work::READ);
    CHECK_FALSE(AppAccess::toast(app).shown());
    next_frame(app);
    CHECK(editor.menu().map_files().work() == wh::app::MapFilesWindow::Work::NONE);
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(editor.logs, "the picture Junk.tga isn't imported: User\\Import\\Junk.tga can't be imported: ") == 1);
    CHECK(editor.menu().map_files().kind() == wh::app::MapFilesWindow::Kind::IMPORT);
    CHECK_FALSE(editor.menu().map_edit().value().colour());

    // The picture, smaller than a map, asks on STRETCH: Enter stretches it
    // over the map, which keeps its header.
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    next_frame(app);
    CHECK(logged(editor.logs, "imported the picture Moon.bmp") == 1);
    REQUIRE(editor.menu().map_files().kind() == wh::app::MapFilesWindow::Kind::FIT);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(editor.menu().map_files().work() == wh::app::MapFilesWindow::Work::CUT);
    CHECK_FALSE(editor.menu().map_edit().value().colour());
    next_frame(app);
    CHECK_FALSE(editor.menu().map_files().kind().has_value());
    REQUIRE(editor.menu().map_edit().value().colour());
    CHECK(editor.menu().map_edit().value().map() == made);
    const auto& picture = editor.menu().map_edit().value().picture().value();
    CHECK(picture.width == 1920);
    CHECK(picture.pixels.front() == 1);
    CHECK(picture.pixels.back() == 1);
}

TEST_CASE("the Map editor loads a picture map from SavedLevels, shows it, and saves it again as a .PNG", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    OnMapEditor editor;
    App& app = editor.app;
    const wh::testing::CapturedLogs& logs = editor.logs;
    REQUIRE(editor.edited_after_frames(2));

    // A picture as the editor writes one: sky, then earth from row 300 in
    // stripes of two colours.
    constexpr std::size_t EARTH_FROM = 300;
    wh::assets::MapPicture picture;
    picture.header = editor.menu().map_edit().value().map();
    picture.header.seed = 0x1357;
    picture.width = 640;
    picture.height = 400;
    picture.palette_count = 3;
    picture.palette[1] = wh::assets::Rgb{.red = 200, .green = 120, .blue = 40};
    picture.palette[2] = wh::assets::Rgb{.red = 30, .green = 160, .blue = 60};
    picture.pixels.resize(std::size_t{picture.width} * picture.height);
    for (std::size_t i = EARTH_FROM * picture.width; i < picture.pixels.size(); ++i) {
        picture.pixels[i] = static_cast<std::uint8_t>(1 + i / picture.width / 16 % 2);
    }

    const auto png = wh::assets::write_map_png(picture);
    REQUIRE(png);
    editor.game.game.write("User\\SavedLevels\\Drawn.PNG", png.value());
    // A picture map takes its theme from the Custom folder.
    editor.game.game.archive(
        wh::assets::land_level_archive_path(wh::assets::ThmType::PNG, picture.header.terrain().index).value(),
        wh::assets::test::terrain_records());

    // Load a saved map lists it, lit: Enter loads it in colour mode, and the
    // editor shows the picture.
    open_files_row(editor, FilesRow::LOAD);
    REQUIRE(editor.menu().map_files().rows().size() == 1);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "loaded the map Drawn.PNG") == 1);
    REQUIRE(editor.menu().map_edit().value().colour());
    CHECK(editor.menu().map_edit().value().map().seed == picture.header.seed);
    // The map built is the picture, as a map file, not an island of its
    // header.
    CHECK(logged(logs, "the mapedit model builds: Map file") == 1);
    CHECK(editor.edited_after_frames(3));

    // Save this map, two rows down, keeps the loaded name, whose extension
    // goes: it asks before saving over Drawn.PNG, and writes the same
    // picture.
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    REQUIRE(editor.menu().map_files().kind() == wh::app::MapFilesWindow::Kind::SAVE);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(editor.menu().map_files().asks_over());
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(logs, "saved the map Drawn") == 1);
    const std::vector<std::uint8_t> saved = saved_level(editor, "Drawn.PNG");
    CHECK(saved == editor.menu().map_edit().value().saved_png());
    const auto read = wh::assets::read_map_png(saved);
    REQUIRE(read);
    CHECK(read->header == editor.menu().map_edit().value().map());
    CHECK(read->palette == picture.palette);
    CHECK(read->pixels == picture.pixels);
    CHECK_FALSE(AppAccess::toast(app).shown());
}

TEST_CASE("a picture map libpng warns about loads, and a toast says so", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    OnMapEditor editor;
    App& app = editor.app;
    wh::assets::MapPicture picture;
    picture.header = editor.menu().map_edit().value().map();
    picture.width = 640;
    picture.height = 32;
    picture.palette_count = 2;
    picture.pixels.assign(std::size_t{picture.width} * picture.height, 1);
    std::vector<std::uint8_t> png = wh::assets::write_map_png(picture).value();
    // tRNS twice: libpng warns of the second and passes it over. tRNS comes
    // after the signature, IHDR, waLV and PLTE, each chunk 12 bytes more
    // than its data.
    constexpr std::size_t CHUNK_FRAME = 12;
    const std::size_t trns_at = 8 + (CHUNK_FRAME + 13) +
                                (CHUNK_FRAME + wh::assets::write_map_chunk(picture.header).size()) +
                                (CHUNK_FRAME + (3 * std::size_t{picture.palette_count}));
    const auto trns = std::span(png).subspan(trns_at, CHUNK_FRAME + picture.palette_count);
    REQUIRE(std::vector<std::uint8_t>(trns.begin() + 4, trns.begin() + 8) ==
            std::vector<std::uint8_t>{'t', 'R', 'N', 'S'});
    const std::vector<std::uint8_t> again(trns.begin(), trns.end());
    png.insert(png.begin() + static_cast<std::ptrdiff_t>(trns_at + again.size()), again.begin(), again.end());
    editor.game.game.write("User\\SavedLevels\\Faulty.PNG", png);

    open_files_row(editor, FilesRow::LOAD);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(logged(editor.logs, "loaded the map Faulty.PNG") == 1);
    CHECK(logged(editor.logs, "the map Faulty.PNG: ") == 1);
    CHECK(AppAccess::toast(app).shown());
    CHECK(editor.menu().map_edit().value().colour());
}

TEST_CASE("without the game's folder the Map editor saves nothing, and a toast says where to choose it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app(Settings{});
    const wh::testing::CapturedLogs logs;
    to_match_setup(app);
    // Q goes to the Map window, and two rows down from New random map is
    // the Map editor; from its shape, down to New objects, left to Load a
    // saved map and two down to Save this map.
    key_on(app, SDL_SCANCODE_Q, SDLK_Q);
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    REQUIRE(menu_of(app).page() == MenuPage::MAP_EDITOR);
    for (int row = 0; row < 5; ++row) {
        key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    push_text("Rocks");
    app.handle_events();
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the map Rocks isn't saved: choose Worms Armageddon's folder in Settings") == 1);
    CHECK(menu_of(app).map_files().kind() == wh::app::MapFilesWindow::Kind::SAVE);
}

TEST_CASE("without the game's folder the Map editor lists no saved maps, and a toast says where to choose it",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app(Settings{});
    const wh::testing::CapturedLogs logs;
    to_match_setup(app);
    // To the Map editor, then down to New objects, left to Load a saved map.
    key_on(app, SDL_SCANCODE_Q, SDLK_Q);
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    REQUIRE(menu_of(app).page() == MenuPage::MAP_EDITOR);
    for (int row = 0; row < 5; ++row) {
        key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    CHECK(menu_of(app).map_files().kind() == wh::app::MapFilesWindow::Kind::LIST);
    CHECK(menu_of(app).map_files().rows().empty());
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "no saved maps listed: choose Worms Armageddon's folder in Settings") == 1);
}

TEST_CASE("Match setup's Map editor's USE THIS MAP makes its map the match's", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Opened again, the editor's shape's step still rolls a new map.
    OnMapEditor editor;
    App& app = editor.app;
    const wh::testing::CapturedLogs& logs = editor.logs;
    CHECK(editor.edited_after_frames(2));
    editor.back();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(editor.menu().page() == MenuPage::MAP_EDITOR);
    CHECK(logged(logs, "the mapedit model shows the map") == 3);
    editor.step_shape();
    CHECK(editor.edited_after_frames(4));

    // USE THIS MAP makes it the match's, shown at once as it's built.
    REQUIRE(app.draw().has_value());
    for (int row = 0; row < 6; ++row) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(editor.menu().page() == MenuPage::MATCH_SETUP);
    REQUIRE(editor.menu().choices().map.has_value());
    CHECK(std::holds_alternative<wh::assets::MapHeader>(editor.menu().choices().map.value()));
    CHECK(logged(logs, "the match model shows the map") == 3);

    // Back on the page after another, the map built shows at once.
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(editor.menu().page() == MenuPage::GAME);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(editor.menu().page() == MenuPage::MATCH_SETUP);
    CHECK(logged(logs, "the match model shows the map") == 4);
}

TEST_CASE("Match setup's Map library shows the map lit with its seed, and that map is the match's when chosen",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    const wh::testing::CapturedLogs logs;
    App app = hidden_app(game.settings());
    const auto menu = [&app]() -> const MenuScreen& { return std::get<MenuScreen>(AppAccess::screen(app)); };
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(menu().page() == MenuPage::MATCH_SETUP);
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_Q, SDLK_Q);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(menu().page() == MenuPage::MAP_LIBRARY);

    // Its first row lit, the app picks that map's seed, and the card shows it.
    for (int frame = 0; frame < 2; ++frame) {
        REQUIRE(app.draw().has_value());
        app.handle_events();
    }

    const std::vector<std::string_view> maps = wh::game::library_maps();
    REQUIRE(menu().library_lit().has_value());
    const wh::game::LibraryMap lit = menu().library_lit().value();
    CHECK(lit.name == maps.front());

    // Chosen, it is the match's map, with that seed.
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(menu().page() == MenuPage::MATCH_SETUP);
    CHECK(menu().choices().map == wh::game::MatchMapSource(lit));
    CHECK(logged(logs, "the match's map is the library's ") == 1);
}

TEST_CASE("Add a team without the game's folder says where to choose it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    App app = hidden_app();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_E, SDLK_E);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::ADD_TEAM);
    CHECK(logged(logs, "no saved teams: Choose Worms Armageddon's folder in Settings") == 1);
}

TEST_CASE("without the game folder's team file, Add a team says how to make one, and offers no new team", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    const wh::testing::CapturedLogs logs;
    App app = hidden_app(game.settings());
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_E, SDLK_E);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::ADD_TEAM);
    CHECK(logged(logs, "no saved teams: Worms Armageddon makes its team file the first time it starts") == 1);
    // Enter on the page opens no Team editor.
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::ADD_TEAM);
    CHECK_FALSE(std::get<MenuScreen>(AppAccess::screen(app)).team_edit().has_value());

    // Once the game has made the file, Add a team lists its teams.
    save_teams(game, {"1-UP"});
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::MATCH_SETUP);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    REQUIRE(menu_of(app).saved_teams().size() == 1);
    CHECK(wh::assets::team_text(menu_of(app).saved_teams().front().name) == "1-UP");
}

TEST_CASE("Add a team says why the game folder's team file can't be read", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    const std::filesystem::path teams = game.game.folder().root() / "User" / "Teams";
    std::filesystem::create_directories(teams);
    std::ofstream(teams / "WG.WGT") << "not a team file";
    const wh::testing::CapturedLogs logs;
    App app = hidden_app(game.settings());
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_E, SDLK_E);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::ADD_TEAM);
    CHECK(logged(logs, "no saved teams: User\\Teams\\WG.WGT can't be read") == 1);
}

namespace {

// The app on the Team editor, with the second of two saved teams in it.
App on_team_editor(const Settings& settings) {
    App app = hidden_app(settings);
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_E, SDLK_E);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::TEAM_EDITOR);
    REQUIRE(app.draw().has_value());
    return app;
}

// Down from the team's name to the Team window, where Right steps the
// special weapon from the Flame Thrower to the Mole Bomb, and down past the
// grave, the voice and the fanfare to SAVE TEAM, which Enter presses.
void arm_and_save(App& app) {
    for (int down = 0; down < 5; ++down) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    for (int down = 0; down < 4; ++down) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
}

// The game folder's teams 1-UP, then 2-UP on its own grave `grave`, with
// no picture of it kept.
void save_own_grave_team(const GameWithRecordings& game, std::string_view grave) {
    wh::assets::TeamFile file;
    for (const std::string_view name : {"1-UP", "2-UP"}) {
        wh::assets::Team team;
        team.name = wh::assets::make_team_name(name);
        for (std::size_t worm = 0; worm < wh::assets::TEAM_WORM_COUNT; ++worm) {
            team.worm_names.at(worm) = wh::assets::make_team_name(std::format("Worm {}", worm + 1));
        }

        file.teams.push_back(team);
    }

    file.teams.at(1).grave = -1;
    file.teams.at(1).custom_grave = wh::assets::CustomGrave{.file = wh::assets::make_team_path(grave), .picture = {}};
    const wh::filesystem::GameFolder folder(game.game.folder().root());
    REQUIRE(folder.write("User\\Teams\\WG.WGT", wh::assets::write_team_file(file).value()));
}

}  // namespace

TEST_CASE("the Team editor shows the pictures of its team's special weapon and grave the game folder has", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    // The Flame Thrower's picture, and Gravestone 1's from the match's
    // grave1.spr.
    const wh::filesystem::GameFolder folder(game.game.folder().root());
    std::array<wh::assets::Rgb, wh::assets::test::PALETTED_BMP_COLOURS> palette{};
    REQUIRE(folder.write("Graphics\\CreateTeam\\speech.bmp", wh::assets::test::paletted_bmp(1, 1, palette, 0, 0)));
    constexpr std::int32_t WEAPON_SIDE = 68;
    REQUIRE(folder.write("Graphics\\CreateTeam\\Specials\\sw1.bmp",
                         wh::assets::test::paletted_bmp(WEAPON_SIDE, WEAPON_SIDE, palette, 1, 2)));
    const wh::testing::CapturedLogs logs;
    App app = on_team_editor(game.settings());
    CHECK(logged(logs, "the Team editor shows team-weapon") == 1);
    CHECK(logged(logs, "the Team editor shows team-grave") == 1);

    // The next weapon, the Mole Bomb, has no picture. A change reads both
    // again; a step of nothing on the page reads neither. Down from the
    // team's name: four worms, then the weapon.
    constexpr int DOWNS_TO_WEAPON = 5;
    for (int down = 0; down < DOWNS_TO_WEAPON; ++down) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    CHECK(logged(logs, "the Team editor has no team-weapon") == 1);
    CHECK(logged(logs, "the Team editor shows team-grave") == 2);
    press(SDL_SCANCODE_UP, SDLK_UP);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    CHECK(logged(logs, "the Team editor shows team-grave") == 2);
}

TEST_CASE("a team whose own grave file is gone opens on Gravestone 1, and saves it so", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    // The second team's own grave, Skull, has no file in User\\Graves.
    save_own_grave_team(game, "Skull");
    const wh::testing::CapturedLogs logs;
    App app = on_team_editor(game.settings());
    const auto& menu = std::get<MenuScreen>(AppAccess::screen(app));
    REQUIRE(menu.team_edit().has_value());
    CHECK(menu.team_edit().value().team().grave == 0);
    // The game's record keeps the own grave's picture without its name, and
    // the file leaves it out.
    REQUIRE(menu.team_edit().value().team().custom_grave.has_value());
    CHECK(menu.team_edit().value().team().custom_grave.value().file == wh::assets::TeamPath{});
    const auto kept = menu.team_edit().value().team().custom_grave;
    CHECK(logged(logs, "the team's own grave is gone from User\\Graves") == 1);

    arm_and_save(app);
    const auto saved = wh::game::read_saved_teams(game.game.folder().root());
    REQUIRE(saved.has_value());
    REQUIRE(saved->teams.size() == 2);
    CHECK(saved->teams.at(1).grave == 0);
    CHECK_FALSE(saved->teams.at(1).custom_grave.has_value());

    // The listed team, as the game's store holds it, still has it.
    REQUIRE(menu.saved_teams().size() == 2);
    CHECK(menu.saved_teams().at(1).custom_grave == kept);

    // Listed again, from the store, and added to the match, which takes the
    // record's picture.
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::GAME);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_E, SDLK_E);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    REQUIRE(menu_of(app).saved_teams().size() == 2);
    CHECK(menu_of(app).saved_teams().at(1).custom_grave == kept);
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(menu_of(app).choices().teams.teams().size() == 1);
    CHECK(menu_of(app).choices().teams.teams().front().team.custom_grave == kept);
}

TEST_CASE("the Team editor's change as it opens goes in the file with the next save, though it saves nothing",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_own_grave_team(game, "Skull");
    const wh::testing::CapturedLogs logs;
    // 2-UP's own grave is gone: the editor gives it Gravestone 1 as it opens,
    // and Escape leaves it unsaved.
    App app = on_team_editor(game.settings());
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    REQUIRE(wh::game::read_saved_teams(game.game.folder().root()).value().teams.at(1).grave == -1);
    // Added to the match at once, it is as the store holds it: Gravestone 1,
    // with the own grave's picture and no name.
    REQUIRE(menu_of(app).team_edit() == std::nullopt);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).choices().teams.teams().size() == 1);
    const wh::assets::Team& added = menu_of(app).choices().teams.teams().front().team;
    CHECK(added.grave == 0);
    REQUIRE(added.custom_grave.has_value());
    CHECK(added.custom_grave.value().file == wh::assets::TeamPath{});
    CHECK(added.custom_grave.value().picture ==
          wh::game::read_saved_teams(game.game.folder().root()).value().teams.at(1).custom_grave.value().picture);
    // Back to Add a team.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);

    // 1-UP, the first row, saved: the file has 2-UP as the store holds it.
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    REQUIRE(menu_of(app).team_edit().value().place() == 0);
    arm_and_save(app);
    CHECK(logged(logs, "saved the team 1-UP") == 1);
    const auto saved = wh::game::read_saved_teams(game.game.folder().root());
    REQUIRE(saved.has_value());
    REQUIRE(saved->teams.size() == 2);
    CHECK(saved->teams.at(1).grave == 0);
    CHECK_FALSE(saved->teams.at(1).custom_grave.has_value());
}

TEST_CASE("Y in the Team editor gives its eight worms random names, which SAVE TEAM saves", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    // 1-UP and 2-UP; 2-UP's own grave doesn't matter here.
    save_own_grave_team(game, "Skull");
    App app = on_team_editor(game.settings());
    const wh::assets::Team before = menu_of(app).team_edit().value().team();
    // X on the team's name gives it none.
    press(SDL_SCANCODE_F6, SDLK_F6);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    CHECK(menu_of(app).team_edit().value().team() == before);

    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    const auto names = wh::game::random_names();
    const auto listed = [&names](std::string_view name) { return std::ranges::find(names, name) != names.end(); };
    const wh::game::TeamEdit& edit = menu_of(app).team_edit().value();
    CHECK(edit.name(0) == wh::assets::team_text(before.name));
    for (std::size_t worm = 1; worm < wh::game::TEAM_NAME_COUNT; ++worm) {
        CAPTURE(worm);
        CHECK(listed(edit.name(worm)));
    }

    const wh::assets::Team named = edit.team();
    arm_and_save(app);
    const auto saved = wh::game::read_saved_teams(game.game.folder().root());
    REQUIRE(saved.has_value());
    REQUIRE(saved->teams.size() == 2);
    CHECK(saved->teams.at(1).worm_names == named.worm_names);
}

TEST_CASE("the Team editor lists the voices and fanfares, and a save writes the lit ones as the game does", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    // 2-UP's own grave, Skull, is gone, and its voice is the game folder's
    // English, which the installed data has too.
    save_own_grave_team(game, "Skull");
    const wh::filesystem::GameFolder folder(game.game.folder().root());
    const std::vector<std::uint8_t> sound{'R', 'I', 'F', 'F'};
    // Long enough to play on through the case, unless it is stopped.
    constexpr std::size_t LINE_FRAMES = std::size_t{20} * 22050;
    const std::vector<std::uint8_t> line =
        wh::audio::test::wave({.channels = 1,
                               .rate = 22050,
                               .bits = 16,
                               .data = wh::audio::test::samples16(std::vector<std::int16_t>(LINE_FRAMES, 100))});
    REQUIRE(folder.write("Data\\User\\Speech\\English\\IDLE.WAV", line));
    REQUIRE(folder.write("User\\Speech\\English\\IDLE.WAV", sound));
    REQUIRE(folder.write("User\\Fanfare\\Tune.wav", sound));
    REQUIRE(folder.write("User\\Fanfare\\Zulu.wav", sound));
    wh::assets::TeamFile file = wh::assets::read_team_file(folder.read("User\\Teams\\WG.WGT").value()).value().file;
    file.teams.at(1).speech_bank = wh::assets::make_team_path("English");
    file.teams.at(1).speech_bank_built_in = 0;
    file.teams.at(1).fanfare = wh::assets::make_team_path("Gone");
    REQUIRE(folder.write("User\\Teams\\WG.WGT", wh::assets::write_team_file(file).value()));
    App app = on_team_editor(game.settings());
    const auto& menu = std::get<MenuScreen>(AppAccess::screen(app));
    REQUIRE(menu.team_edit().has_value());
    const wh::assets::Team& team = menu.team_edit().value().team();
    // The installed data's English is the list's first, and the fanfare not
    // listed gives way to the list's first.
    CHECK(team.speech_bank_built_in == 1);
    CHECK(wh::assets::team_text(team.fanfare) == "Tune");
    CHECK(team.fanfare_built_in == 0);
    // Opening changed the team's grave in the store, as the game's does, but
    // not its voice, which only a save writes.
    REQUIRE(menu.saved_teams().size() == 2);
    CHECK(menu.saved_teams().at(1).grave == 0);
    CHECK(menu.saved_teams().at(1).speech_bank_built_in == 0);
    CHECK(wh::assets::team_text(menu.saved_teams().at(1).fanfare) == "Gone");

    // Down past the grave to the voice, where Right steps to the game
    // folder's English, whose only line isn't a WAV, and Left back: once the
    // stepper stands still, a sample of the bank lit plays, and the first
    // has none.
    const wh::testing::CapturedLogs logs;
    const auto logged = [&logs](std::string_view text) {
        return std::ranges::count_if(logs.logged(), [text](const auto& entry) { return entry.text == text; });
    };
    for (int down = 0; down < 7; ++down) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    app.handle_events();
    CHECK(team.speech_bank_built_in == 0);
    app.advance(0);
    app.advance(MenuScreen::SAMPLE_DELAY_MS);
    CHECK(logged("the team's voice has no sample to play") == 1);
    CHECK_FALSE(AppAccess::sample_playing(app));
    press(SDL_SCANCODE_LEFT, SDLK_LEFT);
    app.handle_events();
    CHECK(team.speech_bank_built_in == 1);
    app.advance(2 * MenuScreen::SAMPLE_DELAY_MS);
    app.advance(3 * MenuScreen::SAMPLE_DELAY_MS);
    CHECK(logged("the team's voice has no sample to play") == 1);
    CHECK(logged("plays a sample of the team's voice") == 1);
    CHECK(AppAccess::sample_playing(app));

    // Down to the fanfare, where Right steps to Zulu, which isn't a WAV:
    // without the default fanfare there is no sample. With it, Tune, which
    // isn't one either, plays the default.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    app.handle_events();
    CHECK(wh::assets::team_text(team.fanfare) == "Zulu");
    app.advance(4 * MenuScreen::SAMPLE_DELAY_MS);
    app.advance(5 * MenuScreen::SAMPLE_DELAY_MS);
    CHECK(logged("the team's fanfare has no sample to play") == 1);
    REQUIRE(folder.write("Data\\User\\Fanfare\\Simple.wav", line));
    press(SDL_SCANCODE_LEFT, SDLK_LEFT);
    app.handle_events();
    CHECK(wh::assets::team_text(team.fanfare) == "Tune");
    app.advance(6 * MenuScreen::SAMPLE_DELAY_MS);
    app.advance(7 * MenuScreen::SAMPLE_DELAY_MS);
    CHECK(logged("the team's fanfare has no sample to play") == 1);
    CHECK(logged("plays a sample of the team's fanfare") == 1);
    CHECK(AppAccess::sample_playing(app));
    CHECK(logs.warnings().empty());

    // SAVE TEAM closes the editor, and its sample stops.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK_FALSE(menu.team_edit().has_value());
    app.advance(8 * MenuScreen::SAMPLE_DELAY_MS);
    CHECK_FALSE(AppAccess::sample_playing(app));
    const auto saved = wh::game::read_saved_teams(game.game.folder().root());
    REQUIRE(saved.has_value());
    REQUIRE(saved->teams.size() == 2);
    CHECK(wh::assets::team_text(saved->teams.at(1).speech_bank) == "English");
    CHECK(saved->teams.at(1).speech_bank_built_in == 1);
    CHECK(wh::assets::team_text(saved->teams.at(1).fanfare) == "Tune");
    CHECK(saved->teams.at(1).fanfare_built_in == 0);
}

TEST_CASE("a team whose own grave is in User\\Graves opens on it, and the save reads its grave's and flag's files",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_own_grave_team(game, "Skull");
    std::array<wh::assets::Rgb, wh::assets::test::PALETTED_BMP_COLOURS> palette{};
    palette[1] = wh::assets::Rgb{.red = 200, .green = 100, .blue = 50};
    constexpr auto GRAVE_WIDTH = static_cast<std::int32_t>(wh::assets::GravePicture::WIDTH);
    constexpr auto GRAVE_HEIGHT = static_cast<std::int32_t>(wh::assets::GravePicture::HEIGHT);
    const auto bmp = wh::assets::test::paletted_bmp(GRAVE_WIDTH, GRAVE_HEIGHT, palette, 1, 0);
    const auto file = wh::assets::read_grave_picture(bmp);
    REQUIRE(file.has_value());
    const wh::filesystem::GameFolder folder(game.game.folder().root());
    REQUIRE(folder.write("User\\Graves\\Skull.bmp", bmp));
    const wh::testing::CapturedLogs logs;
    App app = on_team_editor(game.settings());
    const auto& menu = std::get<MenuScreen>(AppAccess::screen(app));
    REQUIRE(menu.team_edit().has_value());
    CHECK(menu.team_edit().value().team().grave == -1);
    REQUIRE(menu.team_edit().value().team().custom_grave.has_value());
    CHECK(menu.team_edit().value().team().custom_grave.value().picture == file.value().picture);
    CHECK(logged(logs, "the Team editor shows team-grave") == 1);
    CHECK(logged(logs, "the team's own grave is gone") == 0);
    // The team's flag isn't listed: it takes the default flag, whose file
    // the save reads.
    CHECK(logged(logs, "the team's flag isn't listed: it takes United Kingdom") == 1);
    // As the game's editor does, opening changed the team in the store.
    REQUIRE(menu.saved_teams().size() == 2);
    CHECK(menu.saved_teams().at(1).flag_file == wh::assets::make_team_path("United Kingdom"));
    CHECK(menu.saved_teams().at(1).flag_built_in == 1);

    // The save reads the grave's file as it is then.
    palette[1] = wh::assets::Rgb{.red = 10, .green = 20, .blue = 30};
    const auto changed = wh::assets::test::paletted_bmp(GRAVE_WIDTH, GRAVE_HEIGHT, palette, 1, 0);
    REQUIRE(folder.write("User\\Graves\\Skull.bmp", changed));
    const auto flag = wh::assets::test::paletted_bmp(20, 17, palette, 1, 0);
    REQUIRE(folder.write("User\\Flags\\Default\\United Kingdom.bmp", flag));
    arm_and_save(app);
    const auto saved = wh::game::read_saved_teams(game.game.folder().root());
    REQUIRE(saved.has_value());
    REQUIRE(saved->teams.size() == 2);
    CHECK(saved->teams.at(1).grave == -1);
    REQUIRE(saved->teams.at(1).custom_grave.has_value());
    CHECK(saved->teams.at(1).custom_grave.value().file == wh::assets::make_team_path("Skull"));
    CHECK(saved->teams.at(1).custom_grave.value().picture == wh::assets::read_grave_picture(changed).value().picture);
    CHECK(saved->teams.at(1).flag_file == wh::assets::make_team_path("United Kingdom"));
    // Not listed as the editor opened, so saved as the list's -1.
    CHECK(saved->teams.at(1).flag_built_in == 0xFF);
    CHECK(saved->teams.at(1).flag == wh::assets::read_flag_picture(flag).value().picture);
}

TEST_CASE("a match's team saved again takes its grave's and flag's files as the save reads them", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_own_grave_team(game, "Skull");
    std::array<wh::assets::Rgb, wh::assets::test::PALETTED_BMP_COLOURS> palette{};
    palette[1] = wh::assets::Rgb{.red = 200, .green = 100, .blue = 50};
    constexpr auto GRAVE_WIDTH = static_cast<std::int32_t>(wh::assets::GravePicture::WIDTH);
    constexpr auto GRAVE_HEIGHT = static_cast<std::int32_t>(wh::assets::GravePicture::HEIGHT);
    const wh::filesystem::GameFolder folder(game.game.folder().root());
    REQUIRE(folder.write("User\\Graves\\Skull.bmp",
                         wh::assets::test::paletted_bmp(GRAVE_WIDTH, GRAVE_HEIGHT, palette, 1, 0)));
    App app = on_team_editor(game.settings());
    // Out of the editor, 2-UP into the match.
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).choices().teams.teams().size() == 1);
    REQUIRE(menu_of(app).choices().teams.teams().front().store_index == 1);

    // Back on Add a team, 2-UP edited, and its files changed before it is
    // saved.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    REQUIRE(menu_of(app).team_edit().value().place() == 1);
    palette[1] = wh::assets::Rgb{.red = 10, .green = 20, .blue = 30};
    const auto grave = wh::assets::test::paletted_bmp(GRAVE_WIDTH, GRAVE_HEIGHT, palette, 1, 0);
    REQUIRE(folder.write("User\\Graves\\Skull.bmp", grave));
    const auto flag = wh::assets::test::paletted_bmp(20, 17, palette, 1, 0);
    REQUIRE(folder.write("User\\Flags\\Default\\United Kingdom.bmp", flag));
    arm_and_save(app);

    // The match's team is the team as saved, not as the editor held it.
    REQUIRE(menu_of(app).choices().teams.teams().size() == 1);
    const wh::assets::Team& in_match = menu_of(app).choices().teams.teams().front().team;
    REQUIRE(in_match.custom_grave.has_value());
    CHECK(in_match.custom_grave.value().picture == wh::assets::read_grave_picture(grave).value().picture);
    CHECK(in_match.flag == wh::assets::read_flag_picture(flag).value().picture);
    CHECK(in_match.flag_built_in == 0xFF);
}

TEST_CASE("SAVE TEAM saves the team in the game folder's team file, and goes back to its row", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    const wh::testing::CapturedLogs logs;
    App app = on_team_editor(game.settings());
    arm_and_save(app);
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::ADD_TEAM);
    CHECK_FALSE(AppAccess::toast(app).shown());
    CHECK(logged(logs, "saved the team 2-UP") == 1);
    const auto saved = wh::game::read_saved_teams(game.game.folder().root());
    REQUIRE(saved.has_value());
    REQUIRE(saved->teams.size() == 2);
    CHECK(saved->teams.at(0).team_weapon == wh::assets::TeamWeapon::FLAME_THROWER);
    CHECK(saved->teams.at(1).team_weapon == wh::assets::TeamWeapon::MOLE_BOMB);
    CHECK(wh::assets::team_text(saved->teams.at(1).name) == "2-UP");
}

namespace {

// Something in the way of the team file's new copy, which a save writes
// first: no team file can be written while it is there.
std::filesystem::path block_team_file(const GameWithRecordings& game) {
    const std::filesystem::path in_the_way = game.game.folder().root() / "User" / "Teams" / "WG.WGT.new";
    std::filesystem::create_directories(in_the_way / "in the way");
    return in_the_way;
}

}  // namespace

TEST_CASE("a team that can't be saved says why, and the Team editor keeps it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    const wh::testing::CapturedLogs logs;
    App app = on_team_editor(game.settings());
    const std::filesystem::path in_the_way = block_team_file(game);
    arm_and_save(app);
    const auto& menu = std::get<MenuScreen>(AppAccess::screen(app));
    CHECK(menu.page() == MenuPage::TEAM_EDITOR);
    REQUIRE(menu.team_edit().has_value());
    CHECK(menu.team_edit().value().team().team_weapon == wh::assets::TeamWeapon::MOLE_BOMB);
    CHECK(AppAccess::toast(app).shown());
    // Why depends on the system (write_failure): not that the file changed.
    CHECK(logged(logs, "the team 2-UP isn't saved: User\\Teams\\WG.WGT ") == 1);
    CHECK(logged(logs, "changed since it was read") == 0);

    // The store is kept: once the file can be written, the same team saves.
    std::filesystem::remove_all(in_the_way);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(logged(logs, "saved the team 2-UP") == 1);
    CHECK(logged(logs, "is read again") == 0);
}

namespace {

// Down from the team's name past the Team window's steppers to SAVE TEAM,
// and Right to DELETE TEAM beside it, which Enter presses.
void press_delete_team(App& app) {
    for (int down = 0; down < 9; ++down) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
}

// `text` typed in the lit name field.
void type_name(App& app, const char* text) {
    push_text(text);
    app.handle_events();
    REQUIRE(app.draw().has_value());
}

}  // namespace

TEST_CASE("DELETE TEAM asks first, and its window's DELETE deletes the team from the team file", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP", "3-UP"});
    const wh::testing::CapturedLogs logs;
    App app = on_team_editor(game.settings());
    press_delete_team(app);
    CHECK(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    // Escape keeps the team, and DELETE TEAM asks again.
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    CHECK(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    // Right from CANCEL is DELETE.
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(menu_of(app).page() == MenuPage::ADD_TEAM);
    CHECK(logged(logs, "deleted the team 2-UP") == 1);
    const auto saved = wh::game::read_saved_teams(game.game.folder().root());
    REQUIRE(saved.has_value());
    REQUIRE(saved->teams.size() == 2);
    CHECK(wh::assets::team_text(saved->teams.at(1).name) == "3-UP");
    // 3-UP keeps its slot for the rest of the run.
    CHECK(menu_of(app).choices().slots.slot(1) == 2);
}

TEST_CASE("a team that can't be deleted says why, and the Team editor keeps it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    const wh::testing::CapturedLogs logs;
    App app = on_team_editor(game.settings());
    press_delete_team(app);
    block_team_file(game);
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    CHECK(menu_of(app).team_edit().has_value());
    CHECK(AppAccess::toast(app).shown());
    // Why depends on the system (write_failure): not that the file changed.
    CHECK(logged(logs, "the team 2-UP isn't deleted: User\\Teams\\WG.WGT ") == 1);
    CHECK(logged(logs, "changed since it was read") == 0);

    // The window is closed: Escape leaves the editor, back to Add a team.
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    CHECK(menu_of(app).page() == MenuPage::ADD_TEAM);
}

TEST_CASE("a team file another program changed is read again, and the match's saved teams go", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP", "3-UP"});
    const wh::testing::CapturedLogs logs;
    App app = on_team_editor(game.settings());
    // 2-UP deleted, 3-UP keeps slot 2.
    press_delete_team(app);
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    REQUIRE(menu_of(app).choices().slots.slot(1) == 2);
    // 3-UP, lit in 2-UP's place, into the match, in slot 2.
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).choices().teams.teams().size() == 1);
    REQUIRE(menu_of(app).choices().teams.teams().front().store_index == 2);
    REQUIRE(menu_of(app).page() == MenuPage::MATCH_SETUP);

    // Add a team, under the match's team, which is lit.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);

    // A save the file can't take keeps the store, and the slots it numbers:
    // listed again, 3-UP is still in slot 2.
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    const std::filesystem::path in_the_way = block_team_file(game);
    arm_and_save(app);
    REQUIRE(app.draw().has_value());
    // Why depends on the system (write_failure): not that the file changed.
    CHECK(logged(logs, "the team 1-UP isn't saved: User\\Teams\\WG.WGT ") == 1);
    CHECK(logged(logs, "changed since it was read") == 0);
    std::filesystem::remove_all(in_the_way);
    for (const MenuPage page : {MenuPage::ADD_TEAM, MenuPage::MATCH_SETUP}) {
        press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
        app.handle_events();
        REQUIRE(app.draw().has_value());
        REQUIRE(menu_of(app).page() == page);
    }

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    CHECK(menu_of(app).choices().slots.slot(1) == 2);
    CHECK(menu_of(app).choices().teams.teams().size() == 1);

    // Another program writes the file, then 1-UP is saved.
    save_teams(game, {"1-UP", "3-UP", "Theirs"});
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    arm_and_save(app);
    REQUIRE(app.draw().has_value());
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the team 1-UP isn't saved: User\\Teams\\WG.WGT changed since it was read") == 1);
    CHECK(logged(logs, "User\\Teams\\WG.WGT is read again") == 1);

    // Add a team lists the file as it is now, in slots 0 on, and the match
    // has no saved team in a slot that may name another team now.
    CHECK(menu_of(app).page() == MenuPage::ADD_TEAM);
    CHECK_FALSE(menu_of(app).team_edit().has_value());
    REQUIRE(menu_of(app).saved_teams().size() == 3);
    CHECK(wh::assets::team_text(menu_of(app).saved_teams().at(2).name) == "Theirs");
    CHECK(menu_of(app).choices().slots.slot(1) == 1);
    CHECK(menu_of(app).choices().teams.teams().empty());

    // The next save is over the file read again.
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    arm_and_save(app);
    CHECK(logged(logs, "saved the team 1-UP") == 1);
    const auto saved = wh::game::read_saved_teams(game.game.folder().root());
    REQUIRE(saved.has_value());
    REQUIRE(saved->teams.size() == 3);
    CHECK(saved->teams.at(0).team_weapon == wh::assets::TeamWeapon::MOLE_BOMB);
    CHECK(wh::assets::team_text(saved->teams.at(2).name) == "Theirs");
}

TEST_CASE("a team saved on Your teams over a team file another program changed isn't, and Your teams lists it again",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    const wh::testing::CapturedLogs logs;
    App app = hidden_app(game.settings());
    REQUIRE(app.draw().has_value());
    // Down past the three kinds of game is PLAY, and left of it EDIT TEAMS.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_LEFT, SDLK_LEFT);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::TEAMS);
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::TEAM_EDITOR);

    save_teams(game, {"1-UP", "2-UP", "Theirs"});
    arm_and_save(app);
    REQUIRE(app.draw().has_value());
    CHECK(logged(logs, "the team 1-UP isn't saved: User\\Teams\\WG.WGT changed since it was read") == 1);
    CHECK(logged(logs, "User\\Teams\\WG.WGT is read again") == 1);
    CHECK(menu_of(app).page() == MenuPage::TEAMS);
    REQUIRE(menu_of(app).saved_teams().size() == 3);
    CHECK(wh::assets::team_text(menu_of(app).saved_teams().at(2).name) == "Theirs");

    // The next save is over the file read again.
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    arm_and_save(app);
    CHECK(logged(logs, "saved the team 1-UP") == 1);
    CHECK(menu_of(app).page() == MenuPage::TEAMS);
    REQUIRE(wh::game::read_saved_teams(game.game.folder().root()).value().teams.size() == 3);
}

TEST_CASE("a team deleted from a team file another program changed isn't, and the file is read again", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    const wh::testing::CapturedLogs logs;
    App app = on_team_editor(game.settings());
    press_delete_team(app);
    save_teams(game, {"1-UP", "2-UP", "Theirs"});
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the team 2-UP isn't deleted: User\\Teams\\WG.WGT changed since it was read") == 1);
    CHECK(logged(logs, "User\\Teams\\WG.WGT is read again") == 1);
    // The editor closes on Add a team, which lists the file as it is now.
    CHECK(menu_of(app).page() == MenuPage::ADD_TEAM);
    CHECK_FALSE(menu_of(app).team_edit().has_value());
    REQUIRE(menu_of(app).saved_teams().size() == 3);
    CHECK(wh::assets::team_text(menu_of(app).saved_teams().at(2).name) == "Theirs");
    REQUIRE(wh::game::read_saved_teams(game.game.folder().root()).value().teams.size() == 3);
}

TEST_CASE("a match's saved team saved again after a delete changes in the match, by its slot", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP", "3-UP"});
    const wh::testing::CapturedLogs logs;
    App app = on_team_editor(game.settings());
    // 2-UP deleted: 3-UP, at place 1, keeps slot 2.
    press_delete_team(app);
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    // 3-UP, lit in 2-UP's place, into the match.
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).choices().teams.teams().size() == 1);
    REQUIRE(menu_of(app).choices().teams.teams().front().store_index == 2);

    // Back on Add a team, 3-UP edited and saved.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    REQUIRE(menu_of(app).team_edit().value().place() == 1);
    arm_and_save(app);
    CHECK(logged(logs, "saved the team 3-UP") == 1);
    REQUIRE(menu_of(app).choices().teams.teams().size() == 1);
    CHECK(menu_of(app).choices().teams.teams().front().team.team_weapon == wh::assets::TeamWeapon::MOLE_BOMB);
}

TEST_CASE("another game folder's teams are listed and saved in its own team file", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    const GameWithRecordings other;
    save_teams(other, {"Robots"});
    const std::vector<wh::assets::Team> first = wh::game::read_saved_teams(game.game.folder().root()).value().teams;
    const wh::testing::CapturedLogs logs;
    App app = on_team_editor(game.settings());
    REQUIRE(menu_of(app).saved_teams().size() == 2);
    // Out of the editor and over to the Settings tab, where the General
    // section chooses the folder.
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    for (int tab = 0; tab < 2; ++tab) {
        press(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
        app.handle_events();
        REQUIRE(app.draw().has_value());
    }

    REQUIRE(menu_of(app).page() == MenuPage::SETTINGS_GENERAL);
    AppAccess::choose_folder(app, other.game.folder().root());
    REQUIRE(app.draw().has_value());
    for (int tab = 0; tab < 2; ++tab) {
        press(SDL_SCANCODE_PAGEUP, SDLK_PAGEUP);
        app.handle_events();
        REQUIRE(app.draw().has_value());
    }

    REQUIRE(menu_of(app).page() == MenuPage::GAME);

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_E, SDLK_E);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    REQUIRE(menu_of(app).saved_teams().size() == 1);
    CHECK(wh::assets::team_text(menu_of(app).saved_teams().front().name) == "Robots");
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    arm_and_save(app);
    CHECK(logged(logs, "saved the team Robots") == 1);
    const auto saved = wh::game::read_saved_teams(other.game.folder().root());
    REQUIRE(saved.has_value());
    REQUIRE(saved->teams.size() == 1);
    CHECK(saved->teams.front().team_weapon == wh::assets::TeamWeapon::MOLE_BOMB);
    CHECK(wh::game::read_saved_teams(game.game.folder().root()).value().teams == first);
}

TEST_CASE("Create a new team opens the Team editor on a new team, and SAVE TEAM saves it after the others", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    const wh::testing::CapturedLogs logs;
    App app = hidden_app(game.settings());
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_E, SDLK_E);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    // Up from the first team is Create a new team.
    press(SDL_SCANCODE_UP, SDLK_UP);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    REQUIRE(menu_of(app).team_edit().has_value());
    CHECK(menu_of(app).team_edit().value().is_new());
    CHECK(menu_of(app).team_edit().value().place() == 2);
    REQUIRE(app.draw().has_value());

    // The names typed in, the team's and its worms', 1 to 4 down from it,
    // then 8 to 5 up from SAVE TEAM's left, past the Team window's steppers.
    type_name(app, "Robots");
    for (const char* name : {"R1", "R2", "R3", "R4"}) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
        type_name(app, name);
    }

    for (int down = 0; down < 5; ++down) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    press(SDL_SCANCODE_LEFT, SDLK_LEFT);
    for (const char* name : {"R8", "R7", "R6", "R5"}) {
        type_name(app, name);
        press(SDL_SCANCODE_UP, SDLK_UP);
    }

    REQUIRE(menu_of(app).team_edit().value().problem().empty());
    for (int down = 0; down < 9; ++down) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(menu_of(app).page() == MenuPage::ADD_TEAM);
    CHECK(logged(logs, "saved the team Robots") == 1);
    const auto saved = wh::game::read_saved_teams(game.game.folder().root());
    REQUIRE(saved.has_value());
    REQUIRE(saved->teams.size() == 3);
    const wh::assets::Team& made = saved->teams.at(2);
    CHECK(wh::assets::team_text(made.name) == "Robots");
    CHECK(wh::assets::team_text(made.worm_names.at(0)) == "R1");
    CHECK(wh::assets::team_text(made.worm_names.at(7)) == "R8");
    CHECK(wh::assets::team_text(made.speech_bank) == "English");
    CHECK(wh::assets::team_text(made.flag_file) == "United Kingdom");
}

namespace {

// The app on the scheme's Weapons page: Down from the scheme's name through
// the quick options to Weapons, which Enter opens.
App on_weapons(const Settings& settings) {
    App app = hidden_app(settings);
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    constexpr int DOWNS_TO_WEAPONS = 7;
    for (int down = 0; down < DOWNS_TO_WEAPONS; ++down) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::SCHEME_WEAPONS);
    REQUIRE(app.draw().has_value());
    return app;
}

}  // namespace

namespace {

constexpr std::string_view NONE_READ = "the scheme's weapons show no icons: 0 of 58 read from WA.exe";

}  // namespace

// An app a test, each quick.
TEST_CASE("the Weapons page reads its icons from the game folder's WA.exe, once a folder", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Without WA.exe, none; back on Match setup and in again, it isn't read
    // again.
    GameWithRecordings game;
    const wh::testing::CapturedLogs logs;
    App app = on_weapons(game.settings());
    CHECK(logged(logs, NONE_READ) == 1);
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::MATCH_SETUP);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::SCHEME_WEAPONS);
    REQUIRE(app.draw().has_value());
    CHECK(logged(logs, NONE_READ) == 1);
}

TEST_CASE("the Weapons page reads every icon from a game folder's WA.exe that has them all", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    GameWithRecordings game;
    const wh::filesystem::GameFolder folder(game.game.folder().root());
    REQUIRE(folder.write("WA.exe", wh::assets::test::game_program()));
    const wh::testing::CapturedLogs logs;
    App app = on_weapons(game.settings());
    CHECK(logged(logs, "the scheme's weapons") == 0);
}

TEST_CASE("the Weapons page without a game folder shows no icons", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    App app = on_weapons({});
    CHECK(logged(logs, NONE_READ) == 1);
}

namespace {

// A run whose --game-dir names `run`, a game folder with recordings, two
// saved teams, a scheme and a WA.exe with the weapon icons, while the
// settings keep `kept`, a folder with nothing.
struct RunFolder {
    RunFolder() {
        save_teams(game, {"1-UP", "2-UP"});
        REQUIRE(
            wh::game::save_user_scheme(run(), "Mine", wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()))
                .has_value());
        REQUIRE(wh::filesystem::GameFolder(run()).write("WA.exe", wh::assets::test::game_program()));
    }

    [[nodiscard]] std::filesystem::path run() const { return game.game.folder().root(); }

    [[nodiscard]] App app() const {
        Settings settings;
        settings.game.folder = kept.root();
        return hidden_app(settings, run());
    }

    GameWithRecordings game;
    TempFolder kept{"wh-app-core-tests"};
};

// The folder line Settings > General shows, two tabs on from Game or Match
// setup.
std::string shown_folder_line(App& app) {
    for (int tab = 0; tab < 2; ++tab) {
        key_on(app, SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    }

    REQUIRE(menu_of(app).page() == MenuPage::SETTINGS_GENERAL);
    next_frame(app);
    return shown_words(AppAccess::ui(app), "menu", "game-folder-path").value_or("(no folder line)");
}

}  // namespace

TEST_CASE("Settings shows the run's game folder, as --game-dir names it, and the settings keep their own", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const RunFolder folders;
    App app = folders.app();
    CHECK(app.settings().game.folder == folders.kept.root());
    CHECK(shown_folder_line(app) == wh::utils::utf8_text(folders.run()));

    // A setting changed shows the settings again, still with the run's folder.
    push(SDL_EVENT_WINDOW_ENTER_FULLSCREEN);
    next_frame(app);
    REQUIRE(app.settings().window.fullscreen);
    CHECK(shown_words(AppAccess::ui(app), "menu", "game-folder-path") == wh::utils::utf8_text(folders.run()));

    // A folder chosen in the settings is the run's and the settings' both.
    const GameWithRecordings other;
    AppAccess::choose_folder(app, other.game.folder().root());
    next_frame(app);
    CHECK(app.settings().game.folder == other.game.folder().root());
    CHECK(shown_words(AppAccess::ui(app), "menu", "game-folder-path") ==
          wh::utils::utf8_text(other.game.folder().root()));
    CHECK_FALSE(AppAccess::toast(app).shown());
}

TEST_CASE("a game folder whose WA.exe holds no built-in schemes starts no match, and Settings says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    game.game.write("WA.exe", wh::assets::test::weapon_icons_program());
    const std::string why =
        "The game folder's WA.exe holds no built-in schemes: WORMHEAD needs Worms Armageddon 3.8.1's WA.exe.";
    const wh::testing::CapturedLogs logs;
    App app = hidden_app(game.settings());
    to_match_setup(app);
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the match doesn't start: " + why) == 1);

    // The General section says why under the folder.
    CHECK(shown_folder_line(app) == wh::utils::utf8_text(game.game.folder().root()));
    CHECK(shown_words(AppAccess::ui(app), "menu", "unread-schemes") == why);

    // A folder whose built-ins read says nothing of them.
    const GameWithRecordings other;
    AppAccess::choose_folder(app, other.game.folder().root());
    next_frame(app);
    CHECK_FALSE(shown_words(AppAccess::ui(app), "menu", "unread-schemes").has_value());
}

TEST_CASE("a game folder whose WA.exe holds no built-in schemes plays no replay, and a toast says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    game.game.write("WA.exe", wh::assets::test::weapon_icons_program());
    const wh::testing::CapturedLogs logs;
    App app = on_replays(game.settings());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(menu_of(app).page() == MenuPage::REPLAYS);
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the replay doesn't play: The game folder's WA.exe holds no built-in schemes") == 1);
    CHECK(logged(logs, "a match of logic version") == 0);
}

TEST_CASE("the Replays page plays the recordings of the run's game folder, as --game-dir names it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The first recording is lit as the page opens, and Enter plays it.
    const RunFolder folders;
    App app = folders.app();
    key_on(app, SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    REQUIRE(menu_of(app).page() == MenuPage::REPLAYS);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    CHECK(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
}

TEST_CASE("Match setup reads the scheme and the weapon icons of the run's game folder, as --game-dir names it",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Match setup steps to the run's scheme, and its Weapons page reads every
    // icon from the run's WA.exe.
    const RunFolder folders;
    const wh::testing::CapturedLogs logs;
    App app = folders.app();
    to_match_setup(app);
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    CHECK(menu_of(app).choices().scheme.name() == "Mine");
    constexpr int DOWNS_TO_WEAPONS = 7;
    for (int down = 0; down < DOWNS_TO_WEAPONS; ++down) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    REQUIRE(menu_of(app).page() == MenuPage::SCHEME_WEAPONS);
    CHECK(logged(logs, "the scheme's weapons") == 0);
}

TEST_CASE("Add a team lists the teams of the run's game folder, as --game-dir names it, and F5 starts a match",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const RunFolder folders;
    App app = folders.app();
    to_match_setup(app);
    add_two_teams(app);
    static_cast<void>(start_match(app));
}

TEST_CASE("the Team editor shows the pictures of the run's game folder, as --game-dir names it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Match setup, E to Add a team, and F5 on its second row edits 2-UP.
    // The run's folder has graves but no special weapon pictures.
    const RunFolder folders;
    const wh::testing::CapturedLogs logs;
    App app = folders.app();
    to_match_setup(app);
    press(SDL_SCANCODE_E, SDLK_E);
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    REQUIRE(menu_of(app).page() == MenuPage::ADD_TEAM);
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_F5, SDLK_F5);
    REQUIRE(menu_of(app).page() == MenuPage::TEAM_EDITOR);
    CHECK(logged(logs, "the Team editor shows team-grave") == 1);
}

TEST_CASE("without the game's folder the Replays page lists nothing to play", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = on_replays({});
    const wh::testing::CapturedLogs logs;
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::REPLAYS);
    CHECK(app.draw().has_value());
    CHECK(logs.warnings().empty());
    CHECK(app.running());
}

TEST_CASE("the menu's keys that change its page sound a click through the whole app, as its tabs do", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TempFolder temp("wh-app-core-tests");
    write_button_sounds(temp.root());
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        App app = hidden_app(Settings{}, temp.root());
        opened = audio_driver() == "disk";
        app.handle_events();
        // Each press, and what it sounds played out before the next.
        const auto press = [&app, &disk](SDL_Scancode scancode, SDL_Keycode keycode) {
            push_key(scancode, keycode, true);
            push_key(scancode, keycode, false);
            app.handle_events();
            disk.let_play();
        };

        // Page Down to Replays, Escape back to Game, and Escape on Game,
        // which changes nothing.
        press(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
        press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
        press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    // At the settings' volume, half by default.
    const std::int16_t click =
        button_level_at(ButtonSound::CLICK, Settings::Sound::DEFAULT_VOLUME, temp.root(), wh::sound::SOUND_RATE);
    CHECK(heard_in(device).sounds == std::vector{click, click});
}

TEST_CASE("the menu's music stops while a recording from the Replays page plays, and starts over after it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    write_menu_music(game.game.folder().root());
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        App app = on_replays(game.settings());
        opened = audio_driver() == "disk";
        // A hidden window opens without the keyboard, where the music is
        // silent, until it has it.
        push(SDL_EVENT_WINDOW_FOCUS_GAINED);
        app.handle_events();
        disk.let_play();

        // The first recording is lit as the page opens, and Enter plays it.
        press(SDL_SCANCODE_RETURN, SDLK_RETURN);
        app.handle_events();
        AppAccess::finish_loading(app);
        REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
        disk.let_play();

        press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
        app.handle_events();
        REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
        disk.let_play();
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    // The music, the silence of the match, and the music again.
    const Heard heard = heard_in(device);
    const std::int16_t music =
        music_level_at(Settings::Sound::DEFAULT_VOLUME, game.game.folder().root(), wh::sound::SOUND_RATE);
    CHECK(heard.sounds == std::vector{music, music});
    CHECK(heard.last == music);
}

TEST_CASE("a match played here is heard at the game volume while the window is in front, until it is left", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Not the default volume, so the one in the settings is the one heard;
    // an explosion long enough to play on while the device takes its frames.
    constexpr int SOME_VOLUME = 40;
    constexpr std::size_t EXPLOSION_FRAMES = std::size_t{2} * wh::sound::SOUND_RATE;
    constexpr std::uint64_t PLAYED_MS = 10 * FrameClock::FRAME_MS;
    constexpr std::uint32_t MAP_SEED = 1234;

    const GameWithRecordings game;
    const std::filesystem::path folder = game.game.folder().root();
    wh::test::write_match_sound(folder, wh::ids::EffectSample::EXPLOSION1, EXPLOSION_FRAMES);
    const wh::game::LocalChoices choices = two_team_match(MAP_SEED);

    Settings settings = game.settings();
    settings.sound.game_volume = SOME_VOLUME;
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        auto match = wh::game::Match::start(choices, folder, wh::testing::folder_builtin_schemes(folder),
                                            wh::controls::default_bindings())
                         .value();
        const std::shared_ptr<wh::sound::MatchSound> sound = match.sound();
        REQUIRE(sound != nullptr);
        auto app = App::create(
            {.settings = settings, .game_folder = folder, .visibility = Visibility::HIDDEN, .match = std::move(match)});
        REQUIRE(app.has_value());
        opened = audio_driver() == "disk";
        // A hidden window opens without the keyboard, where the match is
        // silent, until it has it.
        push(SDL_EVENT_WINDOW_FOCUS_GAINED);
        app->handle_events();
        // Played as the match's next step ends.
        sound->on_event(wh::sim::SoundStarted{.sound = wh::ids::EffectSample::EXPLOSION1});
        for (std::uint64_t now = 0; now <= PLAYED_MS; now += FrameClock::FRAME_MS) {
            app->advance(now);
        }

        disk.let_play();
        escape_match(*app, PLAYED_MS + FrameClock::FRAME_MS);
        REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(*app)));
        disk.let_play();
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    // The explosion at the settings' volume, then silence on the menu, which
    // has no sounds in this folder.
    check_heard_until_left(heard_in(device), wh::test::explosion_level_at(folder, SOME_VOLUME));
}

TEST_CASE("a match played here is heard with its music at the share of the game volume the settings keep", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Not the default share, so the one in the settings is the one heard, of
    // the full game volume, as the level it is checked against has; music
    // long enough to play on while the device takes its frames.
    constexpr int SOME_SHARE = 40;
    constexpr std::size_t MUSIC_FRAMES = std::size_t{4} * wh::sound::SOUND_RATE;
    constexpr std::uint64_t PLAYED_MS = 10 * FrameClock::FRAME_MS;
    constexpr std::uint32_t MAP_SEED = 1234;

    const GameWithRecordings game;
    const std::filesystem::path folder = game.game.folder().root();
    wh::test::write_match_music(folder, MUSIC_FRAMES);
    const wh::game::LocalChoices choices = two_team_match(MAP_SEED);

    Settings settings = game.settings();
    settings.sound.game_volume = wh::sound::FULL_VOLUME;
    settings.sound.game_music = SOME_SHARE;
    const TempFolder temp("wh-app-core-tests");
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        auto match = wh::game::Match::start(choices, folder, wh::testing::folder_builtin_schemes(folder),
                                            wh::controls::default_bindings())
                         .value();
        auto app = App::create(
            {.settings = settings, .game_folder = folder, .visibility = Visibility::HIDDEN, .match = std::move(match)});
        REQUIRE(app.has_value());
        opened = audio_driver() == "disk";
        push(SDL_EVENT_WINDOW_FOCUS_GAINED);
        app->handle_events();
        for (std::uint64_t now = 0; now <= PLAYED_MS; now += FrameClock::FRAME_MS) {
            app->advance(now);
        }

        disk.let_play();
        escape_match(*app, PLAYED_MS + FrameClock::FRAME_MS);
        REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(*app)));
        disk.let_play();
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    // The music at the settings' share, then silence on the menu.
    check_heard_until_left(heard_in(device), wh::test::match_music_level_at(folder, SOME_SHARE));
}

namespace {

// The Sound section's sliders move in fives (pages/settings-sound.rml).
constexpr int SLIDER_STEP = 5;

// From the menu as the app opens to the Sound section's slider of `which`:
// two tabs along is Settings, and two sections before its first, Q and Q,
// past the controls, is the sound, which opens on the first slider; the
// others follow it in VOLUMES' order. Each key in its own frame, played out on `disk` when there is one.
void to_slider(App& app, Volume which, const DiskAudio* disk = nullptr) {
    const auto key = [&app, disk](SDL_Scancode scancode, SDL_Keycode keycode) {
        press(scancode, keycode);
        app.handle_events();
        if (disk != nullptr) {
            disk->let_play();
        }
    };

    key(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    key(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    key(SDL_SCANCODE_Q, SDLK_Q);
    key(SDL_SCANCODE_Q, SDLK_Q);
    const auto& volumes = Settings::Sound::VOLUMES;
    const std::ptrdiff_t below_first = std::ranges::find(volumes, which) - volumes.begin();
    for (std::ptrdiff_t tab = 0; tab < below_first; ++tab) {
        key(SDL_SCANCODE_TAB, SDLK_TAB);
    }
}

}  // namespace

TEST_CASE(
    "Left and Right on each of the Sound section's sliders move its volume alone, kept, up to full and no further",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr int SOME = 30;
    constexpr std::uint64_t STILL = App::SAVE_DELAY_MS;
    // The time one slider's moves take, the next slider's starting after it.
    constexpr std::uint64_t A_SLIDER = 6 * STILL;
    Settings settings;
    for (const Volume which : Settings::Sound::VOLUMES) {
        settings.sound.volume(which) = SOME;
    }

    App app = hidden_app(settings);
    app.handle_events();
    std::ignore = app.take_settings_changed();
    to_slider(app, Settings::Sound::VOLUMES.front());

    // Each slider in turn, the next a Tab along. The others stay as they
    // are. A move is kept at once, and saved once the slider has stood
    // still a while.
    Settings::Sound expected = settings.sound;
    std::uint64_t start = 0;
    for (const Volume which : Settings::Sound::VOLUMES) {
        CAPTURE(Settings::Sound::name(which));
        if (which != Settings::Sound::VOLUMES.front()) {
            press(SDL_SCANCODE_TAB, SDLK_TAB);
            app.handle_events();
        }

        press(SDL_SCANCODE_LEFT, SDLK_LEFT);
        app.handle_events();
        app.advance(start);
        expected.volume(which) = SOME - SLIDER_STEP;
        CHECK(app.settings().sound == expected);
        app.advance(start + STILL - 1);
        CHECK_FALSE(app.take_settings_changed());
        app.advance(start + STILL);
        CHECK(app.take_settings_changed());

        // Up to full in one frame, each move carried out as it comes.
        constexpr int TO_FULL = (Settings::Sound::FULL_VOLUME - (SOME - SLIDER_STEP)) / SLIDER_STEP;
        for (int moved = 0; moved < TO_FULL; ++moved) {
            press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
        }

        app.handle_events();
        app.advance(start + (2 * STILL));
        expected.volume(which) = Settings::Sound::FULL_VOLUME;
        CHECK(app.settings().sound == expected);
        app.advance(start + (3 * STILL));
        CHECK(app.take_settings_changed());

        // And no further.
        press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
        app.handle_events();
        app.advance(start + (4 * STILL));
        app.advance(start + (5 * STILL));
        CHECK(app.settings().sound == expected);
        CHECK_FALSE(app.take_settings_changed());
        start += A_SLIDER;
    }
}

TEST_CASE("a slider moved again and again is saved once, after it stands still, and its moves log no info", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr int SOME = 30;
    constexpr std::uint64_t STILL = App::SAVE_DELAY_MS;
    Settings settings;
    settings.sound.ui_music = SOME;
    App app = hidden_app(settings);
    app.handle_events();
    std::ignore = app.take_settings_changed();
    to_slider(app, Volume::UI_MUSIC);

    // A key held down: a move each half of the delay.
    const wh::testing::CapturedLogs logs;
    std::uint64_t now = 0;
    constexpr int MOVES = 4;
    for (int move = 0; move < MOVES; ++move) {
        press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
        app.handle_events();
        app.advance(now);
        CHECK_FALSE(app.take_settings_changed());
        now += STILL / 2;
    }

    CHECK(app.settings().sound.ui_music == SOME + (MOVES * SLIDER_STEP));
    const std::uint64_t last = now - (STILL / 2);
    app.advance(last + STILL - 1);
    CHECK_FALSE(app.take_settings_changed());
    app.advance(last + STILL);
    CHECK(app.take_settings_changed());
    app.advance(last + (2 * STILL));
    CHECK_FALSE(app.take_settings_changed());

    const auto about_volume = [](const wh::testing::Logged& entry) {
        return entry.level >= spdlog::level::info && entry.text.find("volume") != std::string::npos;
    };
    CHECK(std::ranges::none_of(logs.logged(), about_volume));
}

TEST_CASE("a name typed in the General section is kept at once, and saved once it stands still", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint64_t STILL = App::SAVE_DELAY_MS;
    App app = hidden_app();
    app.handle_events();
    std::ignore = app.take_settings_changed();
    // Two tabs along is Settings, on General, which opens on the folder's
    // button; the name's field is under it.
    for (const auto& [scancode, keycode] :
         {std::pair(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN), std::pair(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN),
          std::pair(SDL_SCANCODE_DOWN, SDLK_DOWN)}) {
        press(scancode, keycode);
        app.handle_events();
    }

    push_text("Ola");
    app.handle_events();
    app.advance(0);
    CHECK(app.settings().player.name == "Ola");
    app.advance(STILL - 1);
    CHECK_FALSE(app.take_settings_changed());
    app.advance(STILL);
    CHECK(app.take_settings_changed());
}

namespace {

// On the 1280 by 720 window at 1.5x the UI scale's Right arrow is here; at
// 1x it is far above, and here is empty.
constexpr float ON_RIGHT_ARROW_AT_1_5X_X = 648.0F;
constexpr float ON_RIGHT_ARROW_AT_1_5X_Y = 320.0F;

// From the menu as the app opens to the Display section: two tabs along is
// Settings, on General, and E is Display, which opens on the window's
// stepper, with the scale's under it.
void to_display_section(App& app) {
    app.handle_events();
    for (const auto& [scancode, keycode] :
         {std::pair(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN), std::pair(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN),
          std::pair(SDL_SCANCODE_E, SDLK_E)}) {
        press(scancode, keycode);
        app.handle_events();
    }
}

}  // namespace

TEST_CASE("the Display section's UI scale steps with Left and Right, goes round with Enter, and is saved at once",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using Scale = Settings::UI::Scale;
    App app = hidden_app(Settings{});
    app.handle_events();
    std::ignore = app.take_settings_changed();
    to_display_section(app);
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    app.handle_events();

    // At Automatic, Left is the end.
    press(SDL_SCANCODE_LEFT, SDLK_LEFT);
    app.handle_events();
    CHECK(app.settings().ui.scale == Scale::AUTOMATIC);
    CHECK_FALSE(app.take_settings_changed());

    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    app.handle_events();
    CHECK(app.settings().ui.scale == Scale::X1);
    CHECK(app.take_settings_changed());

    // The pages take the step at once: at 1.5x a click lands on the arrow.
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    app.handle_events();
    CHECK(app.settings().ui.scale == Scale::X1_5);
    REQUIRE(app.draw().has_value());
    push_click(ON_RIGHT_ARROW_AT_1_5X_X, ON_RIGHT_ARROW_AT_1_5X_Y);
    app.handle_events();
    CHECK(app.settings().ui.scale == Scale::X2);

    for (int step = 0; step < 2; ++step) {
        press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
        app.handle_events();
    }

    CHECK(app.settings().ui.scale == Scale::X3);
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    app.handle_events();
    CHECK(app.settings().ui.scale == Scale::X3);

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(app.settings().ui.scale == Scale::AUTOMATIC);
}

TEST_CASE("the Match section's steppers change how a match is drawn, and it is saved at once", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app(Settings{});
    to_display_section(app);
    // E again is Match, which opens on the detail level's stepper, at the
    // most: Right is the end.
    press(SDL_SCANCODE_E, SDLK_E);
    app.handle_events();
    std::ignore = app.take_settings_changed();
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    app.handle_events();
    CHECK(app.settings().match == wh::game::MatchLook{});
    CHECK_FALSE(app.take_settings_changed());

    press(SDL_SCANCODE_LEFT, SDLK_LEFT);
    app.handle_events();
    CHECK(app.settings().match.detail == 4);
    CHECK(app.take_settings_changed());

    // Under it the tags', which a press turns on, and the replay info's,
    // which Left turns off.
    for (const auto& [scancode, keycode] :
         {std::pair(SDL_SCANCODE_DOWN, SDLK_DOWN), std::pair(SDL_SCANCODE_RETURN, SDLK_RETURN),
          std::pair(SDL_SCANCODE_DOWN, SDLK_DOWN), std::pair(SDL_SCANCODE_LEFT, SDLK_LEFT)}) {
        press(scancode, keycode);
        app.handle_events();
    }

    CHECK(app.settings().match == wh::game::MatchLook{.detail = 4, .see_through_tags = true, .replay_info = false});
    CHECK(app.take_settings_changed());

    // Under it the drop shadow's, on out of the box, which a press turns
    // off, then the effects' row, all on out of the box, which a press turns
    // all off and the next all on at High lighting. Under it the Lighting
    // row cycles from High to Off and then Low, and the particles and bloom
    // switches, now on, turn off with a press.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    app.handle_events();
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK_FALSE(app.settings().match.drop_shadow);
    CHECK(app.take_settings_changed());
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    app.handle_events();
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(app.settings().match.lighting == LightingLevel::OFF);
    CHECK_FALSE(app.settings().match.particles);
    CHECK_FALSE(app.settings().match.bloom);
    CHECK(app.take_settings_changed());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(app.settings().match.lighting == LightingLevel::HIGH);
    CHECK(app.settings().match.particles);
    CHECK(app.settings().match.bloom);
    CHECK(app.take_settings_changed());
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    app.handle_events();
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(app.settings().match.lighting == LightingLevel::OFF);
    CHECK(app.take_settings_changed());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(app.settings().match.lighting == LightingLevel::LOW);
    CHECK(app.take_settings_changed());
    for (const auto member : {&wh::game::MatchLook::particles, &wh::game::MatchLook::bloom}) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
        app.handle_events();
        press(SDL_SCANCODE_RETURN, SDLK_RETURN);
        app.handle_events();
        CHECK_FALSE(app.settings().match.*member);
        CHECK(app.take_settings_changed());
    }
}

TEST_CASE("the Display section's V-sync stepper turns vsync off and on, saved at once", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app(Settings{});
    to_display_section(app);
    // V-sync is under the window's and the scale's steppers.
    for (int row = 0; row < 2; ++row) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
        app.handle_events();
    }

    std::ignore = app.take_settings_changed();
    CHECK_FALSE(app.next_frame_ns(SOME_TIME_NS).has_value());
    press(SDL_SCANCODE_LEFT, SDLK_LEFT);
    app.handle_events();
    CHECK_FALSE(app.settings().window.vsync);
    CHECK(app.take_settings_changed());
    REQUIRE(app.draw().has_value());
    CHECK(app.next_frame_ns(SOME_TIME_NS) == SOME_TIME_NS);

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(app.settings().window.vsync);
    CHECK(app.take_settings_changed());
    REQUIRE(app.draw().has_value());
    CHECK_FALSE(app.next_frame_ns(SOME_TIME_NS).has_value());
}

TEST_CASE(
    "the Display section's Renderer stepper has the CPU draw the worlds at once, saved, and a recording played "
    "after it",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = hidden_app(game.settings());
    to_display_section(app);
    // The Renderer is last, under the Screen's stepper.
    for (int row = 0; row < 4; ++row) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
        app.handle_events();
    }

    std::ignore = app.take_settings_changed();
    REQUIRE(app.settings().window.backend == DrawBackend::SDL);
    // Left of SDL on the driver it picked is the CPU, which keeps that pick
    // for the menus, and the menu's sky behind the page is drawn by it at
    // once.
    const wh::testing::CapturedLogs logs;
    press(SDL_SCANCODE_LEFT, SDLK_LEFT);
    app.handle_events();
    CHECK(app.settings().window.backend == DrawBackend::CPU);
    CHECK(app.settings().window.gpu_driver.empty());
    CHECK(app.take_settings_changed());
    CHECK(logged(logs, "the menu's sky drawn by the CPU") == 1);
    REQUIRE(app.draw().has_value());

    // A tab back is Replays, whose first recording is lit and plays on the
    // CPU.
    press(SDL_SCANCODE_PAGEUP, SDLK_PAGEUP);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    CHECK(std::get<MatchScreen>(AppAccess::screen(app)).match().backend() == DrawBackend::CPU);
    for (std::uint64_t now = 0; now <= 10 * FrameClock::FRAME_MS; now += FrameClock::FRAME_MS) {
        app.advance(now);
        REQUIRE(app.draw().has_value());
    }
    // WA.exe draws no version in a match, and neither does the CPU.
    CHECK_FALSE(AppAccess::match_mark(app).shown());
}

TEST_CASE("an app whose settings have the CPU draw the worlds opens and draws, and the stepper's Right is SDL again",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    Settings settings = game.settings();
    settings.window.backend = DrawBackend::CPU;
    App app = hidden_app(settings);
    REQUIRE(app.draw().has_value());
    to_display_section(app);
    for (int row = 0; row < 4; ++row) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
        app.handle_events();
    }

    // Right of the CPU is SDL on the first driver there is.
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    app.handle_events();
    CHECK(app.settings().window.backend == DrawBackend::SDL);
    REQUIRE_FALSE(gpu_drivers().empty());
    CHECK(app.settings().window.gpu_driver == gpu_drivers().front());
    REQUIRE(app.draw().has_value());
}

TEST_CASE("a GPU driver kept that doesn't start here leaves SDL to pick one, and the setting picks no more", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    Settings settings;
    settings.window.gpu_driver = "wh-no-such-driver";
    App app = hidden_app(settings);
    CHECK(app.settings().window.gpu_driver.empty());
    CHECK(app.take_settings_changed());
    REQUIRE(app.draw().has_value());
    CHECK(std::ranges::any_of(logs.warnings(), [](const wh::testing::Logged& warning) {
        return warning.text.starts_with("the GPU driver wh-no-such-driver doesn't start");
    }));
}

TEST_CASE("Reset all settings asks to be pressed again, and puts back all but the game folder, the name and the window",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    Settings settings = game.settings();
    settings.player.name = "Piotr";
    settings.window.vsync = false;
    settings.ui.scale = Settings::UI::Scale::X2;
    settings.sound = {.ui_audio = 10, .ui_music = 20, .game_volume = 30, .game_music = 40, .in_background = true};
    settings.match = {.detail = 2,
                      .see_through_tags = true,
                      .replay_info = false,
                      .lighting = LightingLevel::HIGH,
                      .particles = false,
                      .bloom = false};
    settings.controls.bindings.bind(wh::controls::Action::FIRE, {{.control = Key::A}});
    settings.window.backend = DrawBackend::CPU;
    App app = hidden_app(settings);
    app.handle_events();
    const Settings before = app.settings();
    REQUIRE(before != before.reset());
    std::ignore = app.take_settings_changed();
    const auto keys = [&app](std::initializer_list<std::pair<SDL_Scancode, SDL_Keycode>> pressed) {
        for (const auto& [scancode, keycode] : pressed) {
            press(scancode, keycode);
            app.handle_events();
        }
    };
    constexpr auto DOWN = std::pair(SDL_SCANCODE_DOWN, SDLK_DOWN);
    constexpr auto ENTER = std::pair(SDL_SCANCODE_RETURN, SDLK_RETURN);
    constexpr auto PAGE_DOWN = std::pair(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    // Two tabs along is Settings, on General, which opens on the folder's
    // button; Reset all settings is under the name.
    keys({PAGE_DOWN, PAGE_DOWN, DOWN, DOWN});
    CHECK(AppAccess::reset_step(app) == ResetStep::NONE);
    keys({ENTER});
    CHECK(AppAccess::reset_step(app) == ResetStep::ASKED);
    CHECK(app.settings() == before);
    CHECK_FALSE(app.take_settings_changed());

    // Away and back, it asks again.
    keys({std::pair(SDL_SCANCODE_UP, SDLK_UP)});
    CHECK(AppAccess::reset_step(app) == ResetStep::NONE);
    keys({DOWN, ENTER});
    CHECK(AppAccess::reset_step(app) == ResetStep::ASKED);
    CHECK(app.settings() == before);

    // The Settings tab left and shown again, it asks again too: returning
    // remembers the button that was lit.
    keys({std::pair(SDL_SCANCODE_PAGEUP, SDLK_PAGEUP)});
    CHECK(AppAccess::reset_step(app) == ResetStep::NONE);
    keys({PAGE_DOWN, ENTER});
    CHECK(AppAccess::reset_step(app) == ResetStep::ASKED);
    CHECK(app.settings() == before);

    keys({ENTER});
    CHECK(AppAccess::reset_step(app) == ResetStep::DONE);
    CHECK(app.settings() == before.reset());
    CHECK(app.take_settings_changed());
    // The scale back at Automatic, the pages laid out again keep the focus,
    // and the row still says it's done.
    REQUIRE(app.draw().has_value());
    app.handle_events();
    REQUIRE(app.draw().has_value());
    CHECK(AppAccess::reset_step(app) == ResetStep::DONE);
}

namespace {

// From the menu as the app opens to the Controls section, which opens on the
// first row's keys: two tabs along is Settings, and the section before its
// first, Q, is the controls.
void to_controls(App& app) {
    for (const auto& [scancode, keycode] :
         {std::pair(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN), std::pair(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN),
          std::pair(SDL_SCANCODE_Q, SDLK_Q)}) {
        press(scancode, keycode);
        app.handle_events();
    }

    REQUIRE(menu_of(app).page() == MenuPage::SETTINGS_CONTROLS);
}

std::vector<wh::controls::Control> walk_left(const App& app) {
    std::vector<wh::controls::Control> controls;
    for (const wh::controls::Trigger& trigger :
         app.settings().controls.bindings.triggers(wh::controls::Action::WALK_LEFT)) {
        controls.push_back(trigger.control);
    }

    return controls;
}

}  // namespace

TEST_CASE("a Controls row pressed takes the next key pressed, kept and saved, and Escape leaves it as it was",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app();
    app.handle_events();
    to_controls(app);
    std::ignore = app.take_settings_changed();
    const Settings before = app.settings();
    const auto key = [&app](SDL_Scancode scancode, SDL_Keycode keycode) {
        press(scancode, keycode);
        app.handle_events();
    };

    // Walk left's keys: Enter asks, and Escape answers no, staying on the
    // page.
    key(SDL_SCANCODE_RETURN, SDLK_RETURN);
    key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    CHECK(menu_of(app).page() == MenuPage::SETTINGS_CONTROLS);
    CHECK(app.settings() == before);
    CHECK_FALSE(app.take_settings_changed());

    // A weapon's key is refused, still asking, and the next takes the row,
    // the gamepad's kept after it.
    key(SDL_SCANCODE_RETURN, SDLK_RETURN);
    key(SDL_SCANCODE_F1, SDLK_F1);
    CHECK(app.settings() == before);
    key(SDL_SCANCODE_A, SDLK_A);
    CHECK(walk_left(app) ==
          std::vector<wh::controls::Control>{Key::A, GamepadButton::DPAD_LEFT,
                                             wh::controls::Control::axis(GamepadAxis::LEFT_X, false)});
    CHECK(app.take_settings_changed());

    // Answered, the keys are the page's again: Down lights the next row.
    key(SDL_SCANCODE_DOWN, SDLK_DOWN);
    key(SDL_SCANCODE_RETURN, SDLK_RETURN);
    key(SDL_SCANCODE_D, SDLK_D);
    CHECK(app.settings().controls.bindings.triggers(wh::controls::Action::WALK_RIGHT).front().control ==
          wh::controls::Control(Key::D));

    // A left click leaves it as it was too, as the left button stays Pick
    // and aim at's: G, which no action holds, is no answer after it.
    key(SDL_SCANCODE_RETURN, SDLK_RETURN);
    push_button(true);
    push_button(false);
    app.handle_events();
    key(SDL_SCANCODE_G, SDLK_G);
    const wh::controls::BindingSet& bindings = app.settings().controls.bindings;
    CHECK(bindings.triggers(wh::controls::Action::WALK_RIGHT).front().control == wh::controls::Control(Key::D));
    CHECK(bindings.triggers(wh::controls::Action::POINTER_PRIMARY).front().control ==
          wh::controls::Control(MouseButton::LEFT));
}

TEST_CASE("a Controls row's gamepad column takes the next button or trigger, and a click leaves it as it was",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr Sint16 PULLED = 30000;
    const GamepadsInBackground background;
    App app = hidden_app();
    app.handle_events();
    VirtualGamepad gamepad;
    app.handle_events();
    to_controls(app);
    const Settings before = app.settings();
    const auto button = [&app, &gamepad](SDL_GamepadButton pressed) {
        gamepad.press(pressed, true);
        app.handle_events();
        gamepad.press(pressed, false);
        app.handle_events();
    };

    // Right of Walk left's keys are its buttons. A click answers no.
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    app.handle_events();
    button(SDL_GAMEPAD_BUTTON_SOUTH);
    push_button(true);
    push_button(false);
    app.handle_events();
    CHECK(app.settings() == before);
    // And so does the row's own D-pad left, which keeps the stick's left.
    button(SDL_GAMEPAD_BUTTON_SOUTH);
    button(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    CHECK(menu_of(app).page() == MenuPage::SETTINGS_CONTROLS);
    CHECK(app.settings() == before);

    // Asked again, a trigger takes it, off Zoom in's, and held on, isn't the
    // next section's.
    button(SDL_GAMEPAD_BUTTON_SOUTH);
    gamepad.move(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, PULLED);
    app.handle_events();
    gamepad.move(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, PULLED + 1);
    app.handle_events();
    gamepad.move(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0);
    app.handle_events();
    CHECK(menu_of(app).page() == MenuPage::SETTINGS_CONTROLS);
    const wh::controls::Control right_trigger = wh::controls::Control::axis(GamepadAxis::RIGHT_TRIGGER, true);
    CHECK(walk_left(app) == std::vector<wh::controls::Control>{Key::LEFT, right_trigger});
    CHECK(app.settings().controls.bindings.triggers(wh::controls::Action::ZOOM_IN).empty());

    // Asked again, the next button takes it, off Jump's.
    button(SDL_GAMEPAD_BUTTON_SOUTH);
    button(SDL_GAMEPAD_BUTTON_EAST);
    CHECK(walk_left(app) == std::vector<wh::controls::Control>{Key::LEFT, GamepadButton::EAST});
    for (const wh::controls::Trigger& trigger : app.settings().controls.bindings.triggers(wh::controls::Action::JUMP)) {
        CHECK(trigger.control != wh::controls::Control(GamepadButton::EAST));
    }
}

TEST_CASE("the screen the window is on is kept for the next run, and an app opens where its settings' screen is gone",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Settings settings;
    settings.window.screen = "wh-no-such-screen";
    settings.window.screen_id = "wh-no-such-monitor";
    App app = hidden_app(settings);
    CHECK(app.settings().window.screen == "wh-no-such-screen");
    CHECK(app.settings().window.screen_id == "wh-no-such-monitor");

    // As SDL says when the window moves to another screen: its name, and its
    // monitor's id where the system gives one.
    push(SDL_EVENT_WINDOW_DISPLAY_CHANGED);
    app.handle_events();
    const std::vector<std::string> screens = screen_names();
    CHECK(std::ranges::contains(screens, app.settings().window.screen));
    CHECK(app.settings().window.screen_id != "wh-no-such-monitor");
    REQUIRE(app.draw().has_value());
}

TEST_CASE("an app whose settings have vsync off opens, draws, and draws the menu's frames a frame's time apart",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Settings settings;
    settings.window.vsync = false;
    App app = hidden_app(settings);
    CHECK_FALSE(app.settings().window.vsync);
    REQUIRE(app.draw().has_value());
    // The first frame after goes on at once, and the next waits for the
    // screen's next picture, which is never a second away.
    CHECK(app.next_frame_ns(SOME_TIME_NS) == SOME_TIME_NS);
    const std::optional<std::uint64_t> next = app.next_frame_ns(SOME_TIME_NS + 1);
    REQUIRE(next.has_value());
    CHECK(next > SOME_TIME_NS + 1);
    CHECK(next < SOME_TIME_NS + A_SECOND_NS);
}

TEST_CASE("with vsync off a match's frames come a frame's time apart, as the menu's do", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    Settings settings = game.settings();
    settings.window.vsync = false;
    App app = on_replays(settings);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    // The first frame goes on at once, and the next waits for the screen's
    // next picture, which is never a second away.
    CHECK(app.next_frame_ns(SOME_TIME_NS) == SOME_TIME_NS);
    const std::optional<std::uint64_t> next = app.next_frame_ns(SOME_TIME_NS + 1);
    REQUIRE(next.has_value());
    CHECK(next > SOME_TIME_NS + 1);
    CHECK(next < SOME_TIME_NS + A_SECOND_NS);

    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(app.next_frame_ns(SOME_TIME_NS + A_SECOND_NS).has_value());
}

TEST_CASE("the Sound section's stepper turns the sound in the background on and off, saved at once", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app(Settings{});
    to_display_section(app);
    // Two sections on is Sound, whose stepper is under its four sliders.
    for (const auto& [scancode, keycode] :
         {std::pair(SDL_SCANCODE_E, SDLK_E), std::pair(SDL_SCANCODE_E, SDLK_E), std::pair(SDL_SCANCODE_DOWN, SDLK_DOWN),
          std::pair(SDL_SCANCODE_DOWN, SDLK_DOWN), std::pair(SDL_SCANCODE_DOWN, SDLK_DOWN),
          std::pair(SDL_SCANCODE_DOWN, SDLK_DOWN)}) {
        press(scancode, keycode);
        app.handle_events();
    }

    std::ignore = app.take_settings_changed();
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    app.handle_events();
    CHECK(app.settings().sound.in_background);
    CHECK(app.take_settings_changed());

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK_FALSE(app.settings().sound.in_background);
    CHECK(app.take_settings_changed());
}

TEST_CASE("the Display section's stepper chooses WA's loading screen or the modern one, saved at once", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    App app = hidden_app(Settings{});
    to_display_section(app);
    // The Loading screen is the section's last stepper, under the renderer.
    for (int row = 0; row < 5; ++row) {
        press(SDL_SCANCODE_DOWN, SDLK_DOWN);
        app.handle_events();
    }

    std::ignore = app.take_settings_changed();
    REQUIRE(app.settings().window.modern_loading);
    press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    app.handle_events();
    CHECK_FALSE(app.settings().window.modern_loading);
    CHECK(app.take_settings_changed());

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(app.settings().window.modern_loading);
    CHECK(app.take_settings_changed());
}

TEST_CASE(
    "the porthole's lens is made as the app starts where a match would come in the modern way, else once it "
    "would",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    // On SDL with Modern, at once, so that START doesn't wait for it.
    {
        const App app = hidden_app(game.settings());
        CHECK(AppAccess::lens_made(app));
    }

    // With Classic, none until the Display section's stepper chooses Modern.
    {
        App app = hidden_app(with_wa_loading_screen(game.settings()));
        CHECK_FALSE(AppAccess::lens_made(app));
        to_display_section(app);
        for (int row = 0; row < 5; ++row) {
            press(SDL_SCANCODE_DOWN, SDLK_DOWN);
            app.handle_events();
        }

        // Modern is left of Classic.
        press(SDL_SCANCODE_LEFT, SDLK_LEFT);
        app.handle_events();
        REQUIRE(app.settings().window.modern_loading);
        CHECK(AppAccess::lens_made(app));
    }

    // On the CPU, none until the Renderer stepper chooses SDL.
    {
        Settings settings = game.settings();
        settings.window.backend = DrawBackend::CPU;
        App app = hidden_app(settings);
        CHECK_FALSE(AppAccess::lens_made(app));
        to_display_section(app);
        for (int row = 0; row < 4; ++row) {
            press(SDL_SCANCODE_DOWN, SDLK_DOWN);
            app.handle_events();
        }

        press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
        app.handle_events();
        REQUIRE(app.settings().window.backend == DrawBackend::SDL);
        CHECK(AppAccess::lens_made(app));
    }
}

namespace {

// The UI scale after a click where 1.5x has the Display section's right
// arrow, with `kept` kept: 2x on 1280 by 720 is held to 1.5x, so its arrow is
// in the same place.
Settings::UI::Scale scale_after_click(Settings::UI::Scale kept) {
    Settings settings;
    settings.ui.scale = kept;
    App app = hidden_app(settings);
    to_display_section(app);
    REQUIRE(app.draw().has_value());

    push_click(ON_RIGHT_ARROW_AT_1_5X_X, ON_RIGHT_ARROW_AT_1_5X_Y);
    app.handle_events();
    return app.settings().ui.scale;
}

}  // namespace

// An app a test, each quick.
TEST_CASE("the pages are drawn at the UI scale kept, 1x", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    CHECK(scale_after_click(Settings::UI::Scale::X1) == Settings::UI::Scale::X1);
}

TEST_CASE("the pages are drawn at the UI scale kept, 1.5x", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    CHECK(scale_after_click(Settings::UI::Scale::X1_5) == Settings::UI::Scale::X2);
}

TEST_CASE("the pages are drawn at the UI scale kept, held to what the window holds", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    CHECK(scale_after_click(Settings::UI::Scale::X2) == Settings::UI::Scale::X2_5);
}

TEST_CASE("the menu's buttons sound at the settings' UI audio volume, and after a move of its slider at the new one",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TempFolder temp("wh-app-core-tests");
    write_button_sounds(temp.root());
    constexpr int SOME = 30;
    constexpr int LESS = SOME - SLIDER_STEP;
    const auto at = [&temp](ButtonSound sound, int volume) {
        return button_level_at(sound, volume, temp.root(), wh::sound::SOUND_RATE);
    };
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        Settings settings;
        settings.game.folder = temp.root();
        // The other volumes aren't the buttons'.
        settings.sound = {.ui_audio = SOME, .ui_music = 0, .game_volume = 0};
        App app = hidden_app(settings);
        opened = audio_driver() == "disk";
        app.handle_events();
        to_slider(app, Volume::UI_AUDIO, &disk);

        // Left moves the slider in silence, and Up goes on to the Settings
        // tab.
        press(SDL_SCANCODE_LEFT, SDLK_LEFT);
        app.handle_events();
        disk.let_play();
        press(SDL_SCANCODE_UP, SDLK_UP);
        app.handle_events();
        disk.let_play();
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    // The clicks of Page Down's tabs and Q's sections, and the next hover at
    // the new volume.
    const std::int16_t click = at(ButtonSound::CLICK, SOME);
    CHECK(heard_in(device).sounds == std::vector{click, click, click, click, at(ButtonSound::HOVER, LESS)});
}

TEST_CASE("volumes given from code are held to 0 to 100 and to the sliders' steps as the app opens", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // A volume of its own for each slider, so none is held as another's:
    // over full, Left moves from full; under silence, Right from silence;
    // between two steps, from the nearer, above it or below.
    struct Given {
        int volume;
        bool louder;
        int moved;
    };

    constexpr std::array<Given, Settings::Sound::VOLUMES.size()> GIVEN{
        Given{.volume = 150, .louder = false, .moved = Settings::Sound::FULL_VOLUME - SLIDER_STEP},
        Given{.volume = -5, .louder = true, .moved = SLIDER_STEP}, Given{.volume = 73, .louder = true, .moved = 80},
        Given{.volume = 12, .louder = false, .moved = 5}};
    Settings settings;
    Settings::Sound held;
    for (std::size_t at = 0; at < GIVEN.size(); ++at) {
        settings.sound.volume(Settings::Sound::VOLUMES.at(at)) = GIVEN.at(at).volume;
        held.volume(Settings::Sound::VOLUMES.at(at)) = Settings::Sound::held(GIVEN.at(at).volume);
    }

    App app = hidden_app(settings);
    CHECK(app.settings().sound == held);
    app.handle_events();
    to_slider(app, Settings::Sound::VOLUMES.front());

    // Each slider in turn, the next a Tab along.
    for (std::size_t at = 0; at < GIVEN.size(); ++at) {
        const Volume which = Settings::Sound::VOLUMES.at(at);
        CAPTURE(Settings::Sound::name(which));
        if (at > 0) {
            press(SDL_SCANCODE_TAB, SDLK_TAB);
            app.handle_events();
        }

        if (GIVEN.at(at).louder) {
            press(SDL_SCANCODE_RIGHT, SDLK_RIGHT);
        } else {
            press(SDL_SCANCODE_LEFT, SDLK_LEFT);
        }

        app.handle_events();
        CHECK(app.settings().sound.volume(which) == GIVEN.at(at).moved);
    }
}

TEST_CASE("a move of the UI music slider in the Sound section is heard on the menu's music at once", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Only the music, so the buttons sound nothing over it.
    const TempFolder temp("wh-app-core-tests");
    write_menu_music(temp.root());
    constexpr int SOME = 30;
    constexpr int LESS = SOME - SLIDER_STEP;
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        Settings settings;
        settings.game.folder = temp.root();
        settings.sound.ui_music = SOME;
        App app = hidden_app(settings);
        opened = audio_driver() == "disk";
        // A hidden window opens without the keyboard, where the music is
        // silent, until it has it.
        push(SDL_EVENT_WINDOW_FOCUS_GAINED);
        app.handle_events();
        disk.let_play();
        to_slider(app, Volume::UI_MUSIC);

        press(SDL_SCANCODE_LEFT, SDLK_LEFT);
        app.handle_events();
        disk.let_play();
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    const Heard heard = heard_in(device);
    const std::int16_t less = music_level_at(LESS, temp.root(), wh::sound::SOUND_RATE);
    CHECK(heard.sounds == std::vector{music_level_at(SOME, temp.root(), wh::sound::SOUND_RATE), less});
    CHECK(heard.last == less);
}

TEST_CASE("the game volume's slider in the Sound section keeps its volume, and the menu's music doesn't change with it",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Only the music, so the buttons sound nothing over it.
    const TempFolder temp("wh-app-core-tests");
    write_menu_music(temp.root());
    constexpr int SOME = 30;
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        Settings settings;
        settings.game.folder = temp.root();
        settings.sound = {.ui_audio = SOME, .ui_music = SOME, .game_volume = SOME};
        App app = hidden_app(settings);
        opened = audio_driver() == "disk";
        push(SDL_EVENT_WINDOW_FOCUS_GAINED);
        app.handle_events();
        disk.let_play();
        to_slider(app, Volume::GAME_VOLUME);

        press(SDL_SCANCODE_LEFT, SDLK_LEFT);
        app.handle_events();
        disk.let_play();
        CHECK(app.settings().sound.game_volume == SOME - SLIDER_STEP);
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    const Heard heard = heard_in(device);
    const std::int16_t music = music_level_at(SOME, temp.root(), wh::sound::SOUND_RATE);
    CHECK(heard.sounds == std::vector{music});
    CHECK(heard.last == music);
}

TEST_CASE("a first run opens on the Welcome page, whose USE THIS FOLDER keeps the folder found and opens the Game page",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    const std::filesystem::path folder = game.game.folder().root();
    const wh::testing::CapturedLogs logs;
    App app = hidden_app({}, std::nullopt, wh::app::FirstRun{.found = folder});
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::WELCOME);
    // Its sky is the folder found's, though the settings have none yet.
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).has_world());
    REQUIRE(app.draw().has_value());
    CHECK(logs.warnings().empty());

    // The tabs' keys and Escape keep the page.
    press(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(app.draw().has_value());
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::WELCOME);
    CHECK(app.settings().game.folder.empty());

    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::GAME);
    CHECK(app.settings().game.folder == folder);
    CHECK(app.take_settings_changed());
    REQUIRE(app.draw().has_value());

    // From then on the menu has its tabs.
    press(SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    app.handle_events();
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::REPLAYS);
}

TEST_CASE("on the Welcome page the player's name is over the buttons, kept as typed", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    const std::filesystem::path folder = game.game.folder().root();
    App app = hidden_app({}, std::nullopt, wh::app::FirstRun{.found = folder});
    REQUIRE(app.draw().has_value());
    // Up from USE THIS FOLDER is the name's field, and Down from it the
    // button again.
    press(SDL_SCANCODE_UP, SDLK_UP);
    app.handle_events();
    push_text("Ola");
    app.handle_events();
    CHECK(app.settings().player.name == "Ola");
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::WELCOME);

    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::GAME);
    CHECK(app.settings().player.name == "Ola");
    CHECK(app.settings().game.folder == folder);
}

TEST_CASE(
    "on the Welcome page the field holds the name the settings have, takes no more than a name's letters, "
    "and Up reaches it from either button",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // With a usable folder the focus starts on USE THIS FOLDER, and without
    // one on the only button, the one that chooses one.
    const GameWithRecordings game;
    const bool usable = GENERATE(true, false);
    CAPTURE(usable);
    const std::optional<std::filesystem::path> found =
        usable ? std::optional<std::filesystem::path>{game.game.folder().root()} : std::nullopt;
    Settings settings;
    settings.player.name = "Ola";
    App app = hidden_app(settings, std::nullopt, wh::app::FirstRun{.found = found});
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_UP, SDLK_UP);
    app.handle_events();
    // Typed after what the field holds: the name it opened with.
    press(SDL_SCANCODE_END, SDLK_END);
    push_text("f");
    app.handle_events();
    CHECK(app.settings().player.name == "Olaf");
    // The field takes no more letters than a name has.
    push_text("abcdefghijkl");
    app.handle_events();
    CHECK(app.settings().player.name == "Olafabcdefghijk");
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::WELCOME);
}

TEST_CASE("on a first run with no usable folder found, the Welcome page offers none to use", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TempFolder empty("wh-app-core-tests");
    const bool any_found = GENERATE(false, true);
    const std::optional<std::filesystem::path> found =
        any_found ? std::optional<std::filesystem::path>{empty.root()} : std::nullopt;
    const wh::testing::CapturedLogs logs;
    App app = hidden_app({}, std::nullopt, wh::app::FirstRun{.found = found});
    REQUIRE(app.draw().has_value());
    CHECK(logs.warnings().empty());
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::WELCOME);
    CHECK(app.settings().game.folder.empty());
    CHECK_FALSE(app.take_settings_changed());
}

TEST_CASE(
    "the WormNET page reads its games from the server the app was given, F6 reads them again, and Escape is "
    "back on its row",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // A WormNET with two games and a silent local network, both on this
    // machine.
    wh::test::FakeWormnet wormnet;
    wormnet.game_lists["AnythingGoes"] =
        "HTTP/1.1 200 OK\r\n\r\n"
        "<GAMELISTSTART>\r\n"
        "<GAME Normal\xA0game Olek 10.0.0.7:17015 49 1 0 3401 1686588496><BR>\r\n"
        "<GAME Pass\xA0me Ola 10.0.0.8 37 1 1 3407 0><BR>\r\n"
        "<GAMELISTEND>\r\n";
    wh::test::FakeLanHost host({.name = "Garden", .host = "Ola", .password = false, .joinable = true});
    host.answering = false;
    const wh::testing::CapturedLogs logs;
    Settings settings;
    settings.player.name = "Skipper";
    auto made = App::create({.settings = settings,
                             .visibility = Visibility::HIDDEN,
                             .wormnet = {.host = "127.0.0.1",
                                         .port = wormnet.port(),
                                         // The settings' name takes its place.
                                         .name = "Options",
                                         .local_query = host.at()}});
    REQUIRE(made.has_value());
    App app = std::move(made).value();
    REQUIRE(app.draw().has_value());

    // The app's frames and the servers', until the games were read `reads`
    // times.
    std::uint64_t now_ms = 0;
    const auto read = [&](std::size_t reads) {
        return wh::test::until([&] {
            wormnet.update();
            host.update();
            app.handle_events();
            app.advance(now_ms += 1);
            REQUIRE(app.draw().has_value());
            return logged(logs, "the games to join were read, 2 listed: 127.0.0.1") == reads;
        });
    };

    // Nothing is asked on the Game page.
    for (int frame = 0; frame < 10; ++frame) {
        wormnet.update();
        app.advance(now_ms += 1);
    }
    CHECK(wormnet.logins == 0);

    // WormNET is the second kind of game.
    press(SDL_SCANCODE_DOWN, SDLK_DOWN);
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::JOIN_GAME);
    REQUIRE(read(1));
    CHECK(wormnet.logins == 1);
    // As the settings' player.
    CHECK(std::ranges::contains(wormnet.chat_lines, "NICK Skipper"));
    CHECK_FALSE(std::ranges::contains(wormnet.chat_lines, "NICK Options"));
    CHECK(host.queries > 0);

    press(SDL_SCANCODE_F6, SDLK_F6);
    REQUIRE(read(2));

    // Back on the Game page the row that opened the page is lit: Enter
    // opens it again.
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    app.handle_events();
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::GAME);
    REQUIRE(app.draw().has_value());
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::JOIN_GAME);
    CHECK(logs.warnings().empty());
}

TEST_CASE("a name typed in the General section is the one Join a game asks with from its next showing", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    wh::test::FakeWormnet wormnet;
    wormnet.game_lists["AnythingGoes"] = wh::test::EMPTY_GAME_LIST;
    wh::test::FakeLanHost host({.name = "Garden", .host = "Ola", .password = false, .joinable = true});
    host.answering = false;
    const wh::testing::CapturedLogs logs;
    auto made = App::create({.visibility = Visibility::HIDDEN,
                             .wormnet = {.host = "127.0.0.1",
                                         .port = wormnet.port(),
                                         // The settings' name takes its place.
                                         .name = "Options",
                                         .local_query = host.at()}});
    REQUIRE(made.has_value());
    App app = std::move(made).value();
    REQUIRE(app.draw().has_value());

    std::uint64_t now_ms = 0;
    const auto frame = [&] {
        wormnet.update();
        host.update();
        app.handle_events();
        app.advance(now_ms += 1);
        REQUIRE(app.draw().has_value());
    };
    const auto read = [&](std::size_t reads) {
        return wh::test::until([&] {
            frame();
            return logged(logs, "the games to join were read, 0 listed: 127.0.0.1") == reads;
        });
    };
    const auto keys = [&](std::initializer_list<std::pair<SDL_Scancode, SDL_Keycode>> pressed) {
        for (const auto& [scancode, keycode] : pressed) {
            press(scancode, keycode);
            frame();
        }
    };

    // WormNET, the second kind of game, asks as Worm: no name is set.
    keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::JOIN_GAME);
    REQUIRE(read(1));
    CHECK(std::ranges::contains(wormnet.chat_lines, "NICK Worm"));

    // Back to the Game page, two tabs along to Settings' General, and Down
    // from the folder's button to the name.
    keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE},
          {SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN},
          {SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN},
          {SDL_SCANCODE_DOWN, SDLK_DOWN}});
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::SETTINGS_GENERAL);
    push_text("Ola");
    frame();
    REQUIRE(app.settings().player.name == "Ola");

    // Up out of the field, and two tabs back is the Game page, on the
    // WormNET row that opened Join a game.
    keys({{SDL_SCANCODE_UP, SDLK_UP},
          {SDL_SCANCODE_PAGEUP, SDLK_PAGEUP},
          {SDL_SCANCODE_PAGEUP, SDLK_PAGEUP},
          {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(std::get<MenuScreen>(AppAccess::screen(app)).page() == MenuPage::JOIN_GAME);
    REQUIRE(read(2));
    CHECK(wormnet.logins == 2);
    CHECK(std::ranges::contains(wormnet.chat_lines, "NICK Ola"));
}

namespace {

namespace lobby = wh::protocol::lobby;

// A team of a player's store, by its name alone.
lobby::StoredTeam stored_team(std::string_view name) {
    lobby::StoredTeam team{};
    team[lobby::stored::IN_USE] = 1;
    std::ranges::transform(name, team.begin() + lobby::stored::NAME,
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
    return team;
}

// The app, as Ola, given a WormNET, a local network and a WormNAT2 proxy on
// this machine, which has 192.0.2.7 for its own address.
// Players connect to the game at `game_port`, and the local network asks it
// for its record at `answer_port`.
App hosting_app(const wh::test::FakeWormnet& wormnet, const wh::test::FakeLanHost& host, std::uint16_t proxy_port,
                Settings settings, std::uint16_t game_port, std::uint16_t answer_port) {
    settings.player.name = "Ola";
    auto made =
        App::create({.settings = settings,
                     .game_folder = settings.game.folder,
                     .visibility = Visibility::HIDDEN,
                     .wormnet = {.host = "127.0.0.1", .port = wormnet.port(), .name = "Ola", .local_query = host.at()},
                     .hosting = {.server = "127.0.0.1",
                                 .server_port = wormnet.port(),
                                 .proxy = "127.0.0.1",
                                 .proxy_port = proxy_port,
                                 .own_addresses = wh::test::looked_up("192.0.2.7"),
                                 .local_answer_at = {.address = wh::network::LOOPBACK, .port = answer_port},
                                 .local_announce_at = std::nullopt,
                                 .game_at = {.address = wh::network::LOOPBACK, .port = game_port},
                                 .country = {}}});
    REQUIRE(made.has_value());
    return std::move(made).value();
}

// A WormNET with one game in #AnythingGoes, a WormNAT2 proxy and a silent
// local network, all on this machine; the app given them, played by the
// keys, with the players the test plays in the game it hosts.
struct HostingApp {
    explicit HostingApp(std::optional<std::uint16_t> proxy_port = std::nullopt, const Settings& settings = {})
        : app(hosting_app(wormnet, host, proxy_port.value_or(proxy.port()), with_game_program(settings), game_port,
                          answer_port)) {
        wormnet.game_lists["AnythingGoes"] =
            "HTTP/1.1 200 OK\r\n\r\n"
            "<GAMELISTSTART>\r\n"
            "<GAME Normal\xA0game Olek 10.0.0.7:17015 49 1 0 3401 1686588496><BR>\r\n"
            "<GAMELISTEND>\r\n";
        host.answering = false;
        REQUIRE(app.draw().has_value());
    }

    void frame() {
        wormnet.update();
        proxy.update();
        host.update();
        app.handle_events();
        app.advance(now_ms += 1);
        for (const std::unique_ptr<LobbyPlayer>& player : players) {
            player->update(static_cast<std::int64_t>(now_ms));
        }
        for (wh::wormnet::HostedLobby* game : games) {
            game->update(static_cast<std::int64_t>(now_ms));
        }
        for (wh::wormnet::JoinedLobby* game : joined) {
            game->update(static_cast<std::int64_t>(now_ms));
        }
        REQUIRE(app.draw().has_value());
    }

    // Frames an engine frame apart, undrawn, as a round plays, until `done`:
    // whether it was within an hour of the app's time.
    [[nodiscard]] bool play(const std::function<bool()>& done) {
        constexpr std::uint64_t MOST_TIME_MS = 60ULL * 60 * 1000;
        for (const std::uint64_t until = now_ms + MOST_TIME_MS; now_ms < until;) {
            wormnet.update();
            proxy.update();
            host.update();
            app.handle_events();
            app.advance(now_ms += FrameClock::FRAME_MS);
            for (wh::wormnet::HostedLobby* game : games) {
                game->update(static_cast<std::int64_t>(now_ms));
            }
            for (wh::wormnet::JoinedLobby* game : joined) {
                game->update(static_cast<std::int64_t>(now_ms));
            }
            if (done()) {
                return true;
            }
        }

        return false;
    }

    [[nodiscard]] bool run(const std::function<bool()>& done) {
        return wh::test::until([&] {
            frame();
            return done();
        });
    }

    void keys(std::initializer_list<std::pair<SDL_Scancode, SDL_Keycode>> pressed) {
        for (const auto& [scancode, keycode] : pressed) {
            press(scancode, keycode);
            frame();
        }
    }

    [[nodiscard]] MenuPage page() const { return std::get<MenuScreen>(AppAccess::screen(app)).page(); }

    // WormNET, the second kind of game, until its game is lit, under its
    // room's head and the local network's.
    void light_the_game() {
        keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(page() == MenuPage::JOIN_GAME);
        REQUIRE(run([&] { return logged(logs, "the games to join were read, 1 listed") == 1; }));
        for (int frame = 0; frame < 5; ++frame) {
            this->frame();
        }
    }

    // Up from the game lit is its room's head, and Enter the room's Host a
    // game.
    void host_a_game() {
        light_the_game();
        keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(page() == MenuPage::HOST_GAME);
    }

    // A player through the proxy.
    LobbyPlayer& join(std::string_view nick, std::optional<std::string> password = std::nullopt) {
        players.push_back(std::make_unique<LobbyPlayer>(nick, "3410", proxy.game_port(), schemes, std::move(password)));
        return *players.back();
    }

    // A player on WormNET straight to the game's own port, as to a game
    // hosted directly.
    LobbyPlayer& join_directly(std::string_view nick) {
        players.push_back(std::make_unique<LobbyPlayer>(nick, "3410", game_port, schemes));
        return *players.back();
    }

    // A player on the local network, at the game's own port.
    LobbyPlayer& join_locally(std::string_view nick) {
        players.push_back(std::make_unique<LobbyPlayer>(nick, wh::protocol::lan::GAME_ID, game_port, schemes));
        return *players.back();
    }

    // Settings with no game folder get one holding only the game's program,
    // which the built-in schemes come from, and the menu's sounds.
    [[nodiscard]] Settings with_game_program(Settings settings) const {
        if (settings.game.folder.empty()) {
            REQUIRE(
                wh::filesystem::GameFolder(program_folder.root()).write("WA.exe", wh::assets::test::game_program()));
            wh::test::write_button_sounds(program_folder.root());
            settings.game.folder = program_folder.root();
        }

        return settings;
    }

    const wh::testing::CapturedLogs logs;
    const TempFolder program_folder{"wh-app-core-tests"};
    wh::test::FakeWormnet wormnet;
    wh::test::FakeWormnat proxy;
    wh::test::FakeLanHost host{{.name = "Garden", .host = "Olek", .password = false, .joinable = true}};
    const wh::app::GameSchemes schemes{wh::assets::test::made_builtin_schemes()};
    const std::uint16_t game_port = wh::test::free_port();
    const std::uint16_t answer_port = wh::test::free_udp_port();
    App app;
    std::vector<std::unique_ptr<LobbyPlayer>> players;
    // Games others host, which the app joins, and others' joins of the game
    // the app hosts.
    std::vector<wh::wormnet::HostedLobby*> games;
    std::vector<wh::wormnet::JoinedLobby*> joined;
    std::uint64_t now_ms = 0;
};

// A game Ewa hosts directly in #AnythingGoes on the app's WormNET, open,
// and that WormNET's list of it, at this machine's `port` and by `id`: the
// id the server gave it, or another.
struct OthersGame {
    // `password`: the one the game asks for, when it asks for one.
    explicit OthersGame(HostingApp& hosting, std::optional<std::string> password = std::nullopt,
                        std::vector<std::uint8_t> wormhead_rules = {})
        : locked(password.has_value())
        , hosted(options(hosting, port, std::move(password), std::move(wormhead_rules)), hosting.schemes, 0) {
        hosting.games.push_back(&hosted);
        REQUIRE(hosting.run([&] { return hosted.game().status() == wh::wormnet::HostedStatus::OPEN; }));
    }

    [[nodiscard]] static wh::wormnet::HostedLobbyOptions options(const HostingApp& hosting, std::uint16_t port,
                                                                 std::optional<std::string> password,
                                                                 std::vector<std::uint8_t> wormhead_rules = {}) {
        wh::wormnet::HostedLobbyOptions options;
        options.lobby.password = std::move(password);
        options.lobby.wormhead_rules = std::move(wormhead_rules);
        options.game.name = "Garden";
        options.game.player = "Ewa";
        options.game.game_at = {.address = wh::network::LOOPBACK, .port = port};
        // Listed at an address of documentation's (RFC 5737); the list the
        // test gives names this machine.
        options.game.wormnet = wh::wormnet::HostedOnWormnet{.host = "127.0.0.1",
                                                            .port = hosting.wormnet.port(),
                                                            .proxy = std::nullopt,
                                                            .address = "192.0.2.7",
                                                            .channel = "#AnythingGoes",
                                                            .country = {}};
        options.lobby.scheme = {.builtin = 5, .modified = false, .body = {}};
        return options;
    }

    [[nodiscard]] std::string listed(std::string_view id) const {
        return std::format(
            "HTTP/1.1 200 OK\r\n\r\n"
            "<GAMELISTSTART>\r\n"
            "<GAME Garden Ewa 127.0.0.1:{} 49 1 {} {} 0><BR>\r\n"
            "<GAMELISTEND>\r\n",
            port, locked ? 1 : 0, id);
    }

    [[nodiscard]] std::vector<std::string> nicks() const {
        std::vector<std::string> in;
        for (const wh::wormnet::LobbyPlayer& player : hosted.players()) {
            in.push_back(player.nick);
        }

        return in;
    }

    std::uint16_t port = wh::test::free_port();
    bool locked = false;
    wh::wormnet::HostedLobby hosted;
};

}  // namespace

TEST_CASE("a room's head on the WormNET page hosts a game in the room, whose lobby Escape leaves and closes", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    hosting.host_a_game();
    CHECK(hosting.wormnet.game_asked.empty());

    // HOST GAME has the focus: Enter starts opening the game on Host a game
    // and opens its lobby once WormNET lists it.
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return hosting.page() == MenuPage::LOBBY; }));
    REQUIRE(hosting.run([&] { return !hosting.wormnet.game_asked.empty(); }));
    const std::string& created = hosting.wormnet.game_asked.front();
    CHECK(created.starts_with("Cmd=Create&Name=Ola%12s\xA0game&"));
    CHECK(created.contains("&Chan=AnythingGoes&"));
    LobbyPlayer& ewa = hosting.join("Ewa");
    REQUIRE(hosting.run([&] { return ewa.client().step() == wh::protocol::lobby::Step::LOBBY; }));

    // Escape goes back to the WormNET page, and the game closes: its
    // player's connection ends and WormNET takes it off.
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosting.page() == MenuPage::JOIN_GAME);
    REQUIRE(hosting.run([&] { return ewa.gone() && hosting.wormnet.game_asked.size() == 2; }));
    CHECK(hosting.wormnet.game_asked.back().starts_with("Cmd=Close&GameID=3410&"));
    CHECK_FALSE(AppAccess::toast(hosting.app).shown());
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE(
    "a hosted game shows the opening window on Host a game while connecting, survives tab switches, and opens the "
    "lobby or cancels",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    hosting.host_a_game();
    hosting.proxy.silent = true;

    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::HOST_GAME);
    REQUIRE(hosting.run([&] { return hosting.proxy.hosts == 1; }));
    hosting.frame();

    const wh::rmlui::UI& ui = AppAccess::ui(hosting.app);
    CHECK(ui.box("menu", "host-opening-window").has_value());
    CHECK(shown_words(ui, "menu", "host-opening-status") == "Reaching the WormNAT2 proxy…");
    CHECK(MenuScreen::focused(ui) == "host-opening-cancel");

    // Switching away and back while the game is still opening keeps CANCEL focused.
    hosting.keys({{SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN}});
    REQUIRE(hosting.page() == MenuPage::REPLAYS);
    CHECK_FALSE(ui.box("menu", "host-opening-window").has_value());
    hosting.keys({{SDL_SCANCODE_PAGEUP, SDLK_PAGEUP}});
    REQUIRE(hosting.page() == MenuPage::HOST_GAME);
    CHECK(ui.box("menu", "host-opening-window").has_value());
    CHECK(MenuScreen::focused(ui) == "host-opening-cancel");

    // Once the proxy answers and WormNET lists the game, Host a game moves
    // into the lobby.
    hosting.proxy.silent = false;
    hosting.proxy.tell_of(hosting.proxy.game_port());
    REQUIRE(hosting.run([&] { return hosting.page() == MenuPage::LOBBY; }));
    CHECK(hosting.wormnet.game_asked.size() == 1);

    // Leaving the lobby goes back to the WormNET page on the room's head;
    // opening Host a game and hosting again opens on CANCEL, which Enter or
    // Esc cancels while staying on Host a game with HOST GAME focused.
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    REQUIRE(hosting.page() == MenuPage::JOIN_GAME);
    REQUIRE(hosting.run([&] { return hosting.wormnet.game_asked.size() == 2; }));

    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::HOST_GAME);
    hosting.proxy.silent = true;
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::HOST_GAME);
    REQUIRE(hosting.run([&] {
        return ui.box("menu", "host-opening-window").has_value() && MenuScreen::focused(ui) == "host-opening-cancel";
    }));
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    CHECK(hosting.page() == MenuPage::HOST_GAME);
    CHECK_FALSE(ui.box("menu", "host-opening-window").has_value());
    CHECK(MenuScreen::focused(ui) == "host-open");

    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] {
        return ui.box("menu", "host-opening-window").has_value() && MenuScreen::focused(ui) == "host-opening-cancel";
    }));
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosting.page() == MenuPage::HOST_GAME);
    CHECK_FALSE(ui.box("menu", "host-opening-window").has_value());
    CHECK(MenuScreen::focused(ui) == "host-open");
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE(
    "Host a game's WormNAT2 switch, turned off and kept, hosts the room's game directly at this machine's "
    "address",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    hosting.host_a_game();
    std::ignore = hosting.app.take_settings_changed();
    // Up from HOST GAME skips over Rules to the WormNAT2 switch, on as a first
    // run has it; Left turns it off, and the settings keep it.
    CHECK(hosting.app.settings().hosting.wormnat2);
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_LEFT, SDLK_LEFT}});
    CHECK_FALSE(hosting.app.settings().hosting.wormnat2);
    CHECK(hosting.app.take_settings_changed());
    CHECK(logged(hosting.logs, "games in WormNET rooms hosted directly") == 1);

    // Down past Rules and Enter host the game with no proxy, listed at this
    // machine's address and the game's own port, where a player comes straight.
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return hosting.page() == MenuPage::LOBBY; }));
    REQUIRE(hosting.run([&] { return !hosting.wormnet.game_asked.empty(); }));
    CHECK(hosting.wormnet.game_asked.front().contains(std::format("&HostIP=192.0.2.7:{}&", hosting.game_port)));
    LobbyPlayer& ewa = hosting.join_directly("Ewa");
    REQUIRE(hosting.run([&] { return ewa.client().step() == wh::protocol::lobby::Step::LOBBY; }));
    CHECK(hosting.proxy.hosts == 0);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE(
    "the lobby's Add your team brings one of the host's saved teams in, the game open meanwhile, and its row "
    "sets it and takes it out",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    HostingApp hosting(std::nullopt, game.settings());
    hosting.host_a_game();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return hosting.page() == MenuPage::LOBBY; }));
    REQUIRE(hosting.run([&] { return !hosting.wormnet.game_asked.empty(); }));
    LobbyPlayer& ewa = hosting.join("Ewa");
    REQUIRE(hosting.run([&] { return ewa.client().step() == wh::protocol::lobby::Step::LOBBY; }));

    // Down to the host's row, Right to Add your team, and Enter: the saved
    // teams, while the game stays open.
    hosting.keys(
        {{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RIGHT, SDLK_RIGHT}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::ADD_TEAM);
    constexpr int FRAMES = 20;
    for (int frame = 0; frame < FRAMES; ++frame) {
        hosting.frame();
    }
    CHECK_FALSE(ewa.gone());

    // Down to 2-UP and Enter: it goes into the lobby, which shows again, and
    // the player sees it.
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    CHECK(hosting.page() == MenuPage::LOBBY);
    REQUIRE(hosting.run([&] { return ewa.client().teams().size() == 1; }));
    CHECK(wh::protocol::lobby::team_text(ewa.client().teams().front().data, wh::protocol::lobby::team::NAME) == "2-UP");
    CHECK(logged(hosting.logs, "the team 2-UP goes into the game Ola's game") == 1);

    // Again, 2-UP asks for nothing, and Escape goes back to the lobby, which
    // Escape then closes.
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::ADD_TEAM);
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    CHECK(hosting.page() == MenuPage::ADD_TEAM);
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosting.page() == MenuPage::LOBBY);
    CHECK_FALSE(ewa.gone());

    // Up from Add your team to 2-UP's row, and Enter: its Colour, which
    // Right steps, and the player sees it.
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}, {SDL_SCANCODE_RIGHT, SDLK_RIGHT}});
    REQUIRE(hosting.run([&] {
        const auto teams = ewa.client().teams();
        return !teams.empty() && teams.front().data[wh::protocol::lobby::team::COLOUR] == 1;
    }));
    // Left steps it back.
    hosting.keys({{SDL_SCANCODE_LEFT, SDLK_LEFT}});
    REQUIRE(hosting.run([&] {
        const auto teams = ewa.client().teams();
        return !teams.empty() && teams.front().data[wh::protocol::lobby::team::COLOUR] == 0;
    }));
    // Down to Take out, and Enter: 2-UP leaves the game.
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return ewa.client().teams().empty(); }));
    CHECK(logged(hosting.logs, "the team 2-UP leaves the game Ola's game") == 1);
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosting.page() == MenuPage::JOIN_GAME);
    REQUIRE(hosting.run([&] { return ewa.gone(); }));
    // The game folder made here has no sounds.
    CHECK(std::ranges::all_of(hosting.logs.warnings(), [](const wh::testing::Logged& warning) {
        return warning.text.starts_with("no menu sounds");
    }));
}

TEST_CASE("a game on the WormNET page is joined as Enter is pressed on it, and its lobby Escape leaves", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    OthersGame garden(hosting);
    hosting.wormnet.game_lists["AnythingGoes"] = garden.listed("3410");
    hosting.light_the_game();

    // The game is lit: Enter joins it by the player's nick, and its lobby
    // shows.
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    REQUIRE(hosting.run([&] { return garden.hosted.players().size() == 2; }));
    CHECK(garden.nicks() == std::vector<std::string>{"Ewa", "Ola"});
    REQUIRE(hosting.run([&] { return logged(hosting.logs, "in the game Garden of Ewa") == 1; }));

    // Escape is the WormNET page again, and the player leaves the game.
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosting.page() == MenuPage::JOIN_GAME);
    REQUIRE(hosting.run([&] { return garden.hosted.players().size() == 1; }));
    CHECK(logged(hosting.logs, "leaving the game Garden") == 1);
    CHECK_FALSE(AppAccess::toast(hosting.app).shown());
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE(
    "a game on the local network is joined from the WormNET page as Enter is pressed on it, and its lobby "
    "Escape leaves",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    hosting.wormnet.game_lists["AnythingGoes"] = wh::test::EMPTY_GAME_LIST;
    // Ewa hosts Garden on this machine, and the local network's answer names
    // its port.
    const std::uint16_t port = wh::test::free_port();
    wh::wormnet::HostedLobbyOptions options;
    options.game.name = "Garden";
    options.game.player = "Ewa";
    options.game.game_at = {.address = wh::network::LOOPBACK, .port = port};
    options.lobby.scheme = {.builtin = 5, .modified = false, .body = {}};
    wh::wormnet::HostedLobby garden(std::move(options), hosting.schemes, 0);
    hosting.games.push_back(&garden);
    REQUIRE(hosting.run([&] { return garden.game().status() == wh::wormnet::HostedStatus::OPEN; }));
    hosting.host.game = {.name = "Garden", .host = "Ewa", .password = false, .joinable = true, .port = port};
    hosting.host.answering = true;

    // WormNET, where the local network's game is lit as it comes.
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::JOIN_GAME);
    REQUIRE(hosting.run([&] { return MenuScreen::focused(AppAccess::ui(hosting.app)) == "join-row-1"; }));

    // Enter joins it by the player's nick, at the address its answer came
    // from, and its lobby shows.
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    REQUIRE(hosting.run([&] { return garden.players().size() == 2; }));
    CHECK(logged(hosting.logs, std::format("joining the game Garden of Ewa at 127.0.0.1:{} as Ola", port)) == 1);
    REQUIRE(hosting.run([&] { return logged(hosting.logs, "in the game Garden of Ewa") == 1; }));

    // Escape is the WormNET page again, and the player leaves the game.
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosting.page() == MenuPage::JOIN_GAME);
    REQUIRE(hosting.run([&] { return garden.players().size() == 1; }));
    CHECK(logged(hosting.logs, "leaving the game Garden") == 1);
    CHECK_FALSE(AppAccess::toast(hosting.app).shown());
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("the lobby names a saved team by its store slot, after a delete too", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP", "3-UP"});
    HostingApp hosting(std::nullopt, game.settings());
    // Match setup's Add a team, 2-UP's Team editor, and its DELETE TEAM and
    // the window's DELETE: 3-UP keeps slot 2 at the file's second place.
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN},
                  {SDL_SCANCODE_E, SDLK_E},
                  {SDL_SCANCODE_RETURN, SDLK_RETURN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_F5, SDLK_F5}});
    REQUIRE(hosting.page() == MenuPage::TEAM_EDITOR);
    for (int down = 0; down < 9; ++down) {
        hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}});
    }

    hosting.keys({{SDL_SCANCODE_RIGHT, SDLK_RIGHT},
                  {SDL_SCANCODE_RETURN, SDLK_RETURN},
                  {SDL_SCANCODE_RIGHT, SDLK_RIGHT},
                  {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::ADD_TEAM);
    REQUIRE(logged(hosting.logs, "deleted the team 2-UP") == 1);
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}, {SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    REQUIRE(hosting.page() == MenuPage::GAME);

    hosting.host_a_game();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return hosting.page() == MenuPage::LOBBY; }));
    REQUIRE(hosting.run([&] { return !hosting.wormnet.game_asked.empty(); }));
    LobbyPlayer& ewa = hosting.join("Ewa");
    REQUIRE(hosting.run([&] { return ewa.client().step() == wh::protocol::lobby::Step::LOBBY; }));
    // Add your team, then Down to 3-UP and Enter.
    hosting.keys(
        {{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RIGHT, SDLK_RIGHT}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::ADD_TEAM);
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return ewa.client().teams().size() == 1; }));
    const auto brought = ewa.client().teams().front().data;
    CHECK(wh::protocol::lobby::team_text(brought, wh::protocol::lobby::team::NAME) == "3-UP");
    // The store slot in the lobby's team (+0x123).
    constexpr std::size_t STORE_SLOT = 0x123;
    CHECK(brought.at(STORE_SLOT) == 2);
}

TEST_CASE(
    "in a game joined, Add your team brings one of the player's saved teams in, and a press on it takes it "
    "back",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    save_teams(game, {"1-UP", "2-UP"});
    HostingApp hosting(std::nullopt, game.settings());
    OthersGame garden(hosting);
    REQUIRE(garden.hosted.bring_team(0, stored_team("Robaki")));
    hosting.wormnet.game_lists["AnythingGoes"] = garden.listed("3410");
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return logged(hosting.logs, "in the game Garden of Ewa") == 1; }));
    constexpr int FRAMES = 20;
    const auto settle = [&hosting] {
        for (int frame = 0; frame < FRAMES; ++frame) {
            hosting.frame();
        }
    };
    settle();

    // The host holds the teams brought for a while.
    hosting.games.clear();

    // Down to the host's row, Right to its team, Down to Add your team, and
    // Enter: the saved teams; Down to 2-UP and Enter, and the lobby shows
    // again, the place the team takes lit.
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_RIGHT, SDLK_RIGHT},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::ADD_TEAM);
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    CHECK(logged(hosting.logs, "the team 2-UP goes to the game Garden") == 1);

    // The place lit is the first free one, Add your team while 2-UP is on
    // its way: 1-UP, lit as Add a team opens, doesn't go, and Add a team
    // stays.
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::ADD_TEAM);
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    CHECK(hosting.page() == MenuPage::ADD_TEAM);
    CHECK(logged(hosting.logs, "the game Garden takes no team from place 0 of the team file now") == 1);

    // The host takes 2-UP in as the player's, at the place lit.
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    hosting.games.push_back(&garden.hosted);
    REQUIRE(hosting.run([&] { return garden.hosted.teams().size() == 2; }));
    CHECK(garden.hosted.teams()[1].name == "2-UP");
    CHECK(garden.hosted.teams()[1].owner == "Ola");
    settle();

    // Down to Add your team: Add a team says 2-UP is in the lobby, and a
    // press on it asks for nothing.
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::ADD_TEAM);
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    CHECK(hosting.page() == MenuPage::ADD_TEAM);
    CHECK(logged(hosting.logs, "the game Garden takes no team from place 1 of the team file now") == 0);
    CHECK(logged(hosting.logs, "the team 2-UP goes to the game Garden") == 1);

    // Its row, lit, takes it back at a press.
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return garden.hosted.teams().size() == 1; }));
    CHECK(logged(hosting.logs, "the team 2-UP leaves the game Garden") == 1);
    // The game folder made here has no sounds.
    CHECK(std::ranges::all_of(hosting.logs.warnings(), [](const wh::testing::Logged& warning) {
        return warning.text.starts_with("no menu sounds");
    }));
}

TEST_CASE("in a game joined, F5 and Enter say the player's line, /afk readies it with the host, and F6 turns it over",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    OthersGame garden(hosting);
    hosting.wormnet.game_lists["AnythingGoes"] = garden.listed("3410");
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return logged(hosting.logs, "in the game Garden of Ewa") == 1; }));

    hosting.keys({{SDL_SCANCODE_F5, SDLK_F5}});
    push_text("hej");
    hosting.frame();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return garden.hosted.chat().size() == 1; }));
    CHECK(garden.hosted.chat().back().from == "Ola");
    CHECK(garden.hosted.chat().back().text == "hej");

    // Away, the player turns ready as the host does.
    REQUIRE(garden.hosted.bring_team(0, stored_team("Robaki")));
    push_text("/afk");
    hosting.frame();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(logged(hosting.logs, "away in the game Garden") == 1);
    REQUIRE(garden.hosted.press_ready());
    REQUIRE(hosting.run([&] { return garden.hosted.players()[1].ready; }));

    // Say says so: a key typed there adds to it, and the player is back.
    push_text("!");
    hosting.frame();
    CHECK(logged(hosting.logs, "back in the game Garden") == 1);
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return garden.hosted.chat().size() == 2; }));
    const std::string notice = "You're away: you are ready whenever the host is. Type here to come back.";
    const std::string said = garden.hosted.chat().back().text;
    CHECK(said.contains(notice));
    CHECK(said.size() == notice.size() + 1);

    // Out of Say, F6 turns the ready over.
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}, {SDL_SCANCODE_F6, SDLK_F6}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    REQUIRE(hosting.run([&] { return !garden.hosted.players()[1].ready; }));
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("a game with a password asks for it in the lobby as its host does, and Enter in the box lets the player in",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    OthersGame garden(hosting, "Caf\u00e9");
    hosting.wormnet.game_lists["AnythingGoes"] = garden.listed("3410");
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    REQUIRE(hosting.run([&] { return logged(hosting.logs, "the game Garden asks for its password") == 1; }));

    // The box has the focus: the keys type there, and Enter gives it. Esc
    // there goes back as on the lobby (menu screen tests).
    push_text("Caf\u00e9");
    hosting.frame();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    CHECK(logged(hosting.logs, "the password goes to the game Garden") == 1);
    REQUIRE(hosting.run([&] { return logged(hosting.logs, "in the game Garden of Ewa") == 1; }));
    CHECK(garden.nicks() == std::vector<std::string>{"Ewa", "Ola"});
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("a join the game turns away comes back to the WormNET page with a toast that says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Listed by an id the game doesn't have.
    HostingApp hosting;
    OthersGame garden(hosting);
    hosting.wormnet.game_lists["AnythingGoes"] = garden.listed("3999");
    hosting.light_the_game();
    const int lists_read = hosting.wormnet.game_lists_asked;
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    REQUIRE(hosting.run([&] { return hosting.page() == MenuPage::JOIN_GAME; }));
    CHECK(AppAccess::toast(hosting.app).shown());
    CHECK(logged(hosting.logs, "couldn't join the game Garden: It takes its players from WormNET's list only.") == 1);
    CHECK(garden.hosted.players().size() == 1);
    // The games are read again, as the game may be gone.
    REQUIRE(hosting.run([&] { return hosting.wormnet.game_lists_asked > lists_read; }));
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("a game listed with an address too long stays on the WormNET page, and a toast says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // A list keeps no address of 50 bytes or more.
    HostingApp hosting;
    hosting.wormnet.game_lists["AnythingGoes"] = std::format(
        "HTTP/1.1 200 OK\r\n\r\n"
        "<GAMELISTSTART>\r\n"
        "<GAME Garden Ewa {}.example:17011 49 1 0 3410 0><BR>\r\n"
        "<GAMELISTEND>\r\n",
        std::string(50, 'g'));
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    CHECK(hosting.page() == MenuPage::JOIN_GAME);
    CHECK(AppAccess::toast(hosting.app).shown());
    CHECK(logged(hosting.logs, "couldn't join the game Garden: Its host's address is too long.") == 1);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("a quit while in a game joined leaves it, and its host sees the player go", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    OthersGame garden(hosting);
    hosting.wormnet.game_lists["AnythingGoes"] = garden.listed("3410");
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return logged(hosting.logs, "in the game Garden of Ewa") == 1; }));

    push(SDL_EVENT_QUIT);
    REQUIRE(hosting.run([&] { return !hosting.app.running(); }));
    CHECK(logged(hosting.logs, "leaving the game Garden") == 1);
    REQUIRE(hosting.run([&] { return garden.hosted.players().size() == 1; }));
}

TEST_CASE("the WormNAT2 switch the settings kept off hosts the next run's game in a room directly", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Settings settings;
    settings.hosting.wormnat2 = false;
    HostingApp hosting(std::nullopt, settings);
    hosting.host_a_game();
    // Host a game opens on HOST GAME, which hosts the game directly at once.
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return hosting.page() == MenuPage::LOBBY; }));
    REQUIRE(hosting.run([&] { return !hosting.wormnet.game_asked.empty(); }));
    CHECK(hosting.wormnet.game_asked.front().contains(std::format("&HostIP=192.0.2.7:{}&", hosting.game_port)));
    CHECK(hosting.proxy.hosts == 0);
    CHECK_FALSE(hosting.app.settings().hosting.wormnat2);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("the local network's head on the WormNET page hosts a game there, which its players find and join", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    // Up twice from the game lit is the local network's head, over the
    // room's; Enter is Host a game there, and Enter again its HOST GAME.
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::HOST_GAME);
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);

    // A list on the local network finds it by the player's name, and a
    // player there joins it.
    wh::wormnet::GameList list(
        {.host = {},
         .name = "Skipper",
         .local_query = wh::network::Endpoint{.address = wh::network::LOOPBACK, .port = hosting.answer_port}});
    REQUIRE(hosting.run([&] {
        list.update(static_cast<std::int64_t>(hosting.now_ms));
        return !list.games().empty();
    }));
    CHECK(list.games().front().name == "Ola's game");
    LobbyPlayer& ewa = hosting.join_locally("Ewa");
    REQUIRE(hosting.run([&] { return ewa.client().step() == wh::protocol::lobby::Step::LOBBY; }));
    CHECK(hosting.wormnet.game_asked.empty());
    CHECK(hosting.proxy.hosts == 0);

    // Escape is the WormNET page again, and the game closes at once.
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosting.page() == MenuPage::JOIN_GAME);
    REQUIRE(hosting.run([&] { return ewa.gone(); }));
    CHECK_FALSE(AppAccess::toast(hosting.app).shown());
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE(
    "F5 on the lobby goes to Say, which keeps its line while another tab shows, and Enter sends it to the "
    "players; Escape leaves Say first",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::HOST_GAME);
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    LobbyPlayer& ewa = hosting.join_locally("Ewa");
    REQUIRE(hosting.run([&] { return ewa.client().step() == wh::protocol::lobby::Step::LOBBY; }));

    hosting.keys({{SDL_SCANCODE_F5, SDLK_F5}});
    push_text("gg: again?");
    hosting.frame();
    // Left for the Replays tab and back, Say still holds the line.
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE},
                  {SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN},
                  {SDL_SCANCODE_PAGEUP, SDLK_PAGEUP}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    hosting.keys({{SDL_SCANCODE_F5, SDLK_F5}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return !ewa.client().chat().empty(); }));
    const wh::protocol::lobby::ChatLine& heard = ewa.client().chat().back();
    CHECK(heard.type == "GLB");
    CHECK(heard.from == "Ola");
    CHECK(heard.text == "gg: again?");

    // Escape leaves Say, and the game stays; again, it closes and goes to
    // the WormNET page.
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosting.page() == MenuPage::LOBBY);
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosting.page() == MenuPage::JOIN_GAME);
    REQUIRE(hosting.run([&] { return ewa.gone(); }));
    CHECK(ewa.client().chat().size() == 1);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("F6 on the lobby turns the host's ready over, and F7 starts the game once everyone is ready", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::HOST_GAME);
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    LobbyPlayer& ewa = hosting.join_locally("Ewa");
    REQUIRE(hosting.run([&] { return ewa.client().step() == lobby::Step::LOBBY; }));
    REQUIRE(ewa.client().bring_team(0, stored_team("Robaki")));
    REQUIRE(hosting.run([&] { return ewa.client().can_press_ready(); }));

    hosting.keys({{SDL_SCANCODE_F6, SDLK_F6}});
    REQUIRE(hosting.run([&] { return ewa.client().rows()[0][lobby::row::READY] != 0; }));
    // Ewa isn't ready yet: F7 starts nothing.
    hosting.keys({{SDL_SCANCODE_F7, SDLK_F7}});
    REQUIRE(ewa.client().press_ready());
    // Her row is ready once the host took it.
    REQUIRE(hosting.run([&] { return ewa.client().own_ready(); }));
    CHECK(ewa.client().end() == lobby::End::NONE);

    hosting.keys({{SDL_SCANCODE_F7, SDLK_F7}});
    REQUIRE(hosting.run([&] { return ewa.client().end() == lobby::End::STARTED; }));
    CHECK(ewa.client().start().has_value());
    CHECK(logged(hosting.logs, "the game Ola's game starts") == 1);
    CHECK(hosting.logs.warnings().empty());
}

namespace {

// On the 1280 by 720 window, the host's lobby's second player row, and the
// REMOVE of the window it opens.
constexpr float SECOND_PLAYER_ROW_X = 175.0F;
constexpr float SECOND_PLAYER_ROW_Y = 223.0F;
constexpr float REMOVE_PLAYER_X = 770.0F;
constexpr float REMOVE_PLAYER_Y = 382.0F;

}  // namespace

TEST_CASE("a click on another player's row in the host's lobby and REMOVE send the player away", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::HOST_GAME);
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    LobbyPlayer& ewa = hosting.join_locally("Ewa");
    REQUIRE(hosting.run([&] { return ewa.client().step() == lobby::Step::LOBBY; }));
    const auto click = [&hosting](float x, float y) {
        push_click(x, y);
        hosting.frame();
    };

    click(SECOND_PLAYER_ROW_X, SECOND_PLAYER_ROW_Y);
    hosting.frame();
    CHECK(ewa.client().end() == lobby::End::NONE);
    click(REMOVE_PLAYER_X, REMOVE_PLAYER_Y);
    REQUIRE(hosting.run([&] { return ewa.client().end() == lobby::End::GAME_CLOSED; }));
    CHECK(logged(hosting.logs, "Ewa is sent away from the game Ola's game") == 1);
    CHECK(hosting.page() == MenuPage::LOBBY);
    CHECK(hosting.logs.warnings().empty());
}

namespace {

// On the 1280 by 720 window, the Map window's New random map and Map editor.
constexpr float MAP_WINDOW_ROW_X = 640.0F;
constexpr float NEW_RANDOM_MAP_Y = 311.0F;
constexpr float MAP_EDITOR_Y = 395.0F;

}  // namespace

TEST_CASE("the lobby's New random map and the Map editor's USE THIS MAP go to the game hosted, not to Match setup",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::HOST_GAME);
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    LobbyPlayer& ewa = hosting.join_locally("Ewa");
    REQUIRE(hosting.run([&] { return ewa.client().step() == lobby::Step::LOBBY; }));
    REQUIRE(hosting.run([&] { return !ewa.client().map().name.empty(); }));
    const auto menu = [&hosting]() -> const MenuScreen& {
        return std::get<MenuScreen>(AppAccess::screen(hosting.app));
    };
    const std::optional<wh::game::MatchMapSource> match_map = menu().choices().map;
    const auto click = [&hosting](float x, float y) {
        push_click(x, y);
        hosting.frame();
    };
    const auto click_map_row = [&hosting, &click] {
        const std::optional<wh::rmlui::PageBox> box = AppAccess::ui(hosting.app).box("menu", "match-map");
        REQUIRE(box.has_value());
        click(static_cast<float>(box->left) + (static_cast<float>(box->width) * 0.5F),
              static_cast<float>(box->top) + (static_cast<float>(box->height) * 0.5F));
    };

    // New random map: Ewa gets a map file, which is a generated map's, and
    // Match setup's map stays.
    click_map_row();
    click(MAP_WINDOW_ROW_X, NEW_RANDOM_MAP_Y);
    REQUIRE(hosting.run([&] { return ewa.client().map().name.empty() && !ewa.client().map().file.empty(); }));
    const auto made = wh::assets::read_thm(ewa.client().map().file);
    REQUIRE(made.has_value());
    CHECK(made->type == wh::assets::ThmType::GENERATED);
    CHECK(menu().choices().map == match_map);
    CHECK(hosting.page() == MenuPage::LOBBY);

    // The Map editor opens on it; a step of its objects and USE THIS MAP
    // send Ewa the map changed.
    click_map_row();
    click(MAP_WINDOW_ROW_X, MAP_EDITOR_Y);
    REQUIRE(hosting.page() == MenuPage::MAP_EDITOR);
    REQUIRE(menu().map_edit().has_value());
    CHECK(menu().map_edit().value().map() == made->header);
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_RIGHT, SDLK_RIGHT}});
    const wh::assets::MapHeader edited = menu().map_edit().value().map();
    CHECK(edited.objects_percent != made->header.objects_percent);
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    REQUIRE(hosting.run([&] { return ewa.client().map().file == wh::assets::write_generated_thm(edited); }));
    CHECK(menu().choices().map == match_map);
    // With no game folder, the editor's map isn't built, and says so; there
    // is nothing else to warn of.
    CHECK(std::ranges::all_of(hosting.logs.warnings(), [](const wh::testing::Logged& warning) {
        return warning.text.starts_with("the match's map isn't built");
    }));
}

TEST_CASE("the lobby's scheme, quick options and All rules change the hosted game's scheme, not Match setup's",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::HOST_GAME);
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    LobbyPlayer& ewa = hosting.join_locally("Ewa");
    REQUIRE(hosting.run([&] { return ewa.client().step() == lobby::Step::LOBBY; }));
    const auto menu = [&hosting]() -> const MenuScreen& {
        return std::get<MenuScreen>(AppAccess::screen(hosting.app));
    };
    const wh::game::MatchScheme offline_scheme = menu().choices().scheme;
    const std::int32_t initial_builtin = ewa.client().scheme_builtin();

    // Tab -> Players -> Teams (Add your team) -> Match Scheme, then step right.
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_RIGHT, SDLK_RIGHT},
                  {SDL_SCANCODE_RIGHT, SDLK_RIGHT},
                  {SDL_SCANCODE_RIGHT, SDLK_RIGHT}});
    REQUIRE(hosting.run(
        [&] { return ewa.client().scheme_builtin() != initial_builtin && !ewa.client().scheme_modified(); }));
    CHECK(menu().choices().scheme == offline_scheme);

    // Down to Turn time, step right.
    const std::uint8_t turn_before =
        ewa.client().scheme().at(static_cast<std::size_t>(wh::assets::SchemeOption::TURN_TIME));
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RIGHT, SDLK_RIGHT}});
    REQUIRE(hosting.run([&] {
        return ewa.client().scheme_modified() &&
               ewa.client().scheme().at(static_cast<std::size_t>(wh::assets::SchemeOption::TURN_TIME)) != turn_before;
    }));
    CHECK(menu().choices().scheme == offline_scheme);

    // Down to Weapons, down to All rules, Enter to open All rules, step Worm
    // energy, Esc back to the lobby.
    const std::uint8_t energy_before =
        ewa.client().scheme().at(static_cast<std::size_t>(wh::assets::SchemeOption::INITIAL_WORM_ENERGY));
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::SCHEME_RULES);
    hosting.keys({{SDL_SCANCODE_RIGHT, SDLK_RIGHT}, {SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    REQUIRE(hosting.run([&] {
        return ewa.client().scheme_builtin() == wh::game::MatchScheme::CUSTOM &&
               ewa.client().scheme().at(static_cast<std::size_t>(wh::assets::SchemeOption::INITIAL_WORM_ENERGY)) !=
                   energy_before;
    }));
    CHECK(menu().choices().scheme == offline_scheme);
    CHECK(hosting.logs.warnings().empty());
}

namespace {

// The seed a round starts with, and the random bits a host's next round on
// a library map would pick its seed from.
constexpr std::uint32_t ROUND_SEED = 0xC0FFEE;
constexpr std::uint32_t RANDOM = 7;

// The built-in Intermediate with no wait before a turn, no retreat, one
// second a turn, one a round and a sudden death that ends the round: a round
// of two teams ends after their first turns.
lobby::SchemeBody short_round_scheme() {
    constexpr std::int32_t INTERMEDIATE = 2;
    constexpr std::uint8_t NO_WAIT = 0;
    constexpr std::uint8_t TURN_SECONDS = 1;
    // Negative: seconds, not minutes.
    constexpr auto ROUND_SECONDS = static_cast<std::uint8_t>(-1);
    constexpr std::uint8_t ROUND_ENDS = 0;

    lobby::SchemeBody body = wh::assets::test::made_builtin_schemes().load(INTERMEDIATE).bytes;
    body.at(std::to_underlying(SchemeOption::HOT_SEAT_DELAY)) = NO_WAIT;
    body.at(std::to_underlying(SchemeOption::RETREAT_TIME)) = NO_WAIT;
    body.at(std::to_underlying(SchemeOption::TURN_TIME)) = TURN_SECONDS;
    body.at(std::to_underlying(SchemeOption::ROUND_TIME)) = ROUND_SECONDS;
    body.at(std::to_underlying(SchemeOption::SUDDEN_DEATH)) = ROUND_ENDS;
    return body;
}

// A generated map's file, as a lobby sends it (data\current.thm).
std::vector<std::uint8_t> generated_map_file() {
    constexpr std::uint32_t SEED = 1234;
    constexpr std::uint32_t OBJECT_SEED = 5678;
    constexpr std::uint16_t TERRAIN = 3;

    wh::assets::MapHeader header;
    header.seed = SEED;
    header.object_seed = OBJECT_SEED;
    header.terrain_word = TERRAIN;
    std::vector<std::uint8_t> file{2, 0, 0, 0};
    const auto bytes = wh::assets::write_map_header(header);
    file.insert(file.end(), bytes.begin(), bytes.end());
    return file;
}

// The map library's image landscapes, one of which a game hosted here opens
// on, with their theme and their ImgHoles tables. The theme has a sky: a
// round's last picture is drawn as it is left, in the modern way, and one
// without a sky warns that it isn't there, which the cases that want no
// warning would see.
void install_image_landscapes(const GameWithRecordings& game) {
    constexpr std::size_t TABLE_SIZE = 1840;
    constexpr std::uint8_t TABLE_BYTE = 18;
    constexpr std::uint16_t WIDTH = 640;
    constexpr std::uint16_t HEIGHT = 400;
    constexpr std::uint16_t EARTH_FROM = 300;
    constexpr std::uint16_t SKY_WIDTH = 8;
    constexpr std::uint16_t SKY_HEIGHT = 2;
    const wh::assets::Rgb sky_colour{20, 40, 120};

    std::vector<wh::assets::test::ArchiveRecord> theme = wh::assets::test::level_records();
    theme.push_back({"gradient.img", wh::assets::test::palette_picture(
                                         SKY_WIDTH, SKY_HEIGHT, {sky_colour},
                                         [](std::uint16_t /*x*/, std::uint16_t /*y*/) { return std::uint8_t{1}; })});
    game.game.archive(wh::assets::named_map_theme_directory() + "\\Level.dir", theme);
    const auto picture = wh::assets::test::img_file(
        WIDTH, HEIGHT, {{110, 70, 30}, {1, 2, 3}},
        [](std::uint16_t /*x*/, std::uint16_t y) { return static_cast<std::uint8_t>(y >= EARTH_FROM); });
    for (const wh::assets::ImageLandscape& landscape : wh::assets::image_landscapes()) {
        game.game.write(wh::assets::named_map_path(landscape.name), picture);
        game.game.write(wh::assets::imgholes_path(landscape.name), std::vector<std::uint8_t>(TABLE_SIZE, TABLE_BYTE));
    }
}

// A match on the test's side of a round its lobby handed over, on the game
// in `game`.
wh::game::Match round_match(const wh::wormnet::LobbyRound& round, const GameWithRecordings& game,
                            std::optional<wh::game::PlayedRound> before = std::nullopt) {
    auto match = wh::game::Match::start_online({.choices = round.choices,
                                                .links = round.links,
                                                .before = std::move(before),
                                                .rounds_before = round.rounds_before},
                                               game.game.folder().root(),
                                               wh::testing::folder_builtin_schemes(game.game.folder().root()),
                                               wh::controls::default_bindings());
    REQUIRE(match.has_value());
    return std::move(match).value();
}

// How the match of a JoinedRound goes.
struct JoinedRoundOptions {
    // The wins that win it.
    std::uint8_t wins = 2;
    // Whether the app's rounds come in the modern way, or on WA's loading
    // screen.
    bool modern_loading = true;
    // WORMHEAD rules block advertised by the host; empty for standard WA rules.
    std::vector<std::uint8_t> wormhead_rules{};
};

// The app in Ewa's game Garden, which plays short rounds on one of the map
// library's image landscapes (quicker to set up than a generated map), with
// Ewa's team Robaki and the app's 2-UP, both players ready.
struct JoinedRound {
    explicit JoinedRound(const JoinedRoundOptions& options = {})
        : hosting{std::nullopt, options.modern_loading ? game.settings() : with_wa_loading_screen(game.settings())}
        , garden(hosting, std::nullopt, options.wormhead_rules) {
        save_teams(game, {"1-UP", "2-UP"});
        install_image_landscapes(game);
        REQUIRE(garden.hosted.bring_team(0, stored_team("Robaki")));
        lobby::Host& host = *garden.hosted.lobby();
        lobby::SchemeBody scheme = short_round_scheme();
        scheme.at(std::to_underlying(SchemeOption::NUMBER_OF_WINS)) = options.wins;
        REQUIRE(host.set_scheme({.builtin = -1, .modified = true, .body = scheme}));
        const std::string_view landscape = wh::assets::image_landscapes().front().name;
        host.set_map({.named = lobby::named_map(landscape, wh::assets::named_map_cavern(landscape)),
                      .file = {},
                      .oldest_version = -1,
                      .fallback = {}});
        hosting.wormnet.game_lists["AnythingGoes"] = garden.listed("3410");
        hosting.light_the_game();
        hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(hosting.run([&] { return logged(hosting.logs, "in the game Garden of Ewa") == 1; }));
        constexpr int FRAMES = 20;
        for (int frame = 0; frame < FRAMES; ++frame) {
            hosting.frame();
        }

        // Down to Ewa's row, Right to Robaki, Down to Add your team, and
        // Enter; Down to 2-UP, and Enter: the app's team is in.
        hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN},
                      {SDL_SCANCODE_RIGHT, SDLK_RIGHT},
                      {SDL_SCANCODE_DOWN, SDLK_DOWN},
                      {SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(hosting.page() == MenuPage::ADD_TEAM);
        hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(hosting.run([&] { return garden.hosted.teams().size() == 2; }));

        // F6 readies the app's player, and Ewa is ready too.
        hosting.keys({{SDL_SCANCODE_F6, SDLK_F6}});
        REQUIRE(hosting.run([&] {
            const auto players = garden.hosted.players();
            return players.size() == 2 && players[1].ready;
        }));
        REQUIRE(garden.hosted.press_ready());
    }

    // Ewa starts the game: the round is handed over on both machines, and
    // the app plays its own on a match's screen, Ewa's played by `match`.
    void start() {
        REQUIRE(garden.hosted.start(ROUND_SEED));
        REQUIRE(hosting.play([&] {
            return garden.hosted.round() != nullptr &&
                   std::holds_alternative<MatchScreen>(AppAccess::screen(hosting.app));
        }));
        match.emplace(round_match(*garden.hosted.round(), game));
        ewa_end.reset();
        ewa_ended.reset();
    }

    // After the match's first round, both ready again. Ewa cleared every
    // ready flag but told no one, so the app's own still stands from the
    // lobby: F6 takes it back, and F6 once her echo is back readies it.
    void ready_again() {
        REQUIRE(hosting.run([&] {
            if (garden.hosted.players()[1].ready) {
                return true;
            }

            hosting.keys({{SDL_SCANCODE_F6, SDLK_F6}});
            return false;
        }));
        REQUIRE(garden.hosted.press_ready());
    }

    // Ewa's round played on a frame with `devices`, until it ends: then, as
    // on her machine, her lobby takes it back at once. The app's round waits
    // for her at its end until her lobby has it.
    void ewa_frame(wh::controls::Devices& devices) {
        if (ewa_end) {
            return;
        }

        wh::game::Match& round = match.value();
        round.advance(hosting.now_ms, devices);
        ewa_end = round.end();
        if (ewa_end) {
            const wh::game::OnlineRoundEnd& ended = ewa_ended.emplace(round.finish_online(RANDOM).value());
            garden.hosted.round_played(ended.over, ended.rolling_seed, static_cast<std::int64_t>(hosting.now_ms));
        }
    }

    // Both machines' rounds played to their ends, Ewa's with `devices`, and
    // the app's screen the menu again: whether they were.
    [[nodiscard]] bool play_both(wh::controls::Devices& devices) {
        return hosting.play([&] {
            ewa_frame(devices);
            return ewa_end && std::holds_alternative<MenuScreen>(AppAccess::screen(hosting.app));
        });
    }

    const GameWithRecordings game;
    HostingApp hosting;
    OthersGame garden;
    std::optional<wh::game::Match> match;
    // How Ewa's round ended, and what it left, once it did.
    std::optional<wh::game::MatchEnd> ewa_end;
    std::optional<wh::game::OnlineRoundEnd> ewa_ended;
};

// Quit chosen in a round's Escape menu: `escape` opens it, and `click`
// moves the pointer down by its argument and presses, a frame each. The
// pointer goes up past the menu's lines and comes down a step at a time,
// pressing, until a press asks to confirm (over a network Minimise closes the
// menu, and Escape opens it again where it was); then a press on "Yes", where
// the confirmation opens pointing. `shown` is the menu open.
void quit_through_menu(const std::function<void()>& escape, const std::function<void(std::int32_t)>& click,
                       const std::function<wh::game::EscapeMenuShown()>& shown) {
    constexpr std::int32_t PAST_THE_TOP = -1000;
    constexpr std::int32_t STEP = 2;
    // Far more steps than the menu is tall.
    constexpr int MOST_STEPS = 500;
    escape();
    REQUIRE(shown() == wh::game::EscapeMenuShown::MENU);
    click(PAST_THE_TOP);
    for (int steps = 0; steps < MOST_STEPS && shown() != wh::game::EscapeMenuShown::CONFIRMATION; ++steps) {
        if (shown() == wh::game::EscapeMenuShown::NONE) {
            escape();
        }

        click(STEP);
    }

    REQUIRE(shown() == wh::game::EscapeMenuShown::CONFIRMATION);
    click(0);
    CHECK(shown() == wh::game::EscapeMenuShown::NONE);
}

// The app's game on the local network, on one of the map library's image
// landscapes, with the app's team 2-UP and Ewa's Robaki, Ewa joined from
// this machine: both ready, and the round F7 started handed over on both
// machines, the app's on a match's screen, Ewa's played by `match`.
struct HostedRound {
    HostedRound() {
        save_teams(game, {"1-UP", "2-UP"});
        install_image_landscapes(game);
        // Up twice from the game lit is the local network's head; Enter is
        // Host a game there, and Enter again its HOST GAME.
        hosting.light_the_game();
        hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
        hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(hosting.page() == MenuPage::LOBBY);
        // Down to the host's row, Right to Add your team, and Enter; Down to
        // 2-UP, and Enter.
        hosting.keys(
            {{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RIGHT, SDLK_RIGHT}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(hosting.page() == MenuPage::ADD_TEAM);
        hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(hosting.page() == MenuPage::LOBBY);

        ewa.emplace(wh::wormnet::JoinedLobbyOptions{.address = "127.0.0.1",
                                                    .port = hosting.game_port,
                                                    .join = {.nick = "Ewa",
                                                             .game_id = std::string(wh::protocol::lan::GAME_ID),
                                                             .password = std::nullopt,
                                                             .flag = 1,
                                                             .version = {},
                                                             .seed = ROUND_SEED}},
                    hosting.schemes, static_cast<std::int64_t>(hosting.now_ms));
        hosting.joined.push_back(&ewa.value());
        REQUIRE(hosting.run([&] { return ewa->step() == lobby::Step::LOBBY; }));
        REQUIRE(ewa->bring_team(0, stored_team("Robaki")));
        REQUIRE(hosting.run([&] { return ewa->teams().size() == 2 && ewa->ready_takes(); }));
        REQUIRE(ewa->press_ready());
        hosting.keys({{SDL_SCANCODE_F6, SDLK_F6}});
        REQUIRE(hosting.run([&] {
            const auto players = ewa->players();
            return ewa->own_ready() && !players.empty() && players.front().ready;
        }));

        hosting.keys({{SDL_SCANCODE_F7, SDLK_F7}});
        REQUIRE(hosting.play([&] {
            return ewa->round() != nullptr && std::holds_alternative<MatchScreen>(AppAccess::screen(hosting.app));
        }));
        match.emplace(round_match(*ewa->round(), game));
    }

    // Both machines' rounds played to their ends, Ewa's with `devices`, and
    // the app's screen the menu again: whether they were. As on her machine,
    // Ewa's lobby takes her round back as soon as it ends: the app's round
    // waits for her connection until then.
    [[nodiscard]] bool play_both(wh::controls::Devices& devices) {
        bool ewa_back = false;
        return hosting.play([&] {
            if (!ewa_back) {
                match->advance(hosting.now_ms, devices);
                if (match->end()) {
                    ewa_played();
                    ewa_back = true;
                }
            }
            return ewa_back && std::holds_alternative<MenuScreen>(AppAccess::screen(hosting.app));
        });
    }

    // Ewa's round and the app's played on for a second of the app's time,
    // Ewa's with `devices`.
    void play_a_second(wh::controls::Devices& devices) {
        constexpr std::uint64_t A_SECOND_MS = 1000;
        const std::uint64_t until = hosting.now_ms + A_SECOND_MS;
        REQUIRE(hosting.play([&] {
            match->advance(hosting.now_ms, devices);
            return hosting.now_ms >= until;
        }));
    }

    // One frame of the app's round and Ewa's, hers with `devices`.
    void a_frame(wh::controls::Devices& devices) {
        REQUIRE(hosting.play([&] {
            match->advance(hosting.now_ms, devices);
            return true;
        }));
    }

    // Ewa's round played: its session gone, and her lobby told how it ended.
    void ewa_played() {
        const wh::game::OnlineRoundEnd ended = match.value().finish_online(RANDOM).value();
        ewa.value().round_played(ended.over, static_cast<std::int64_t>(hosting.now_ms));
    }

    const GameWithRecordings game;
    HostingApp hosting{std::nullopt, game.settings()};
    // Once the app's game is open.
    std::optional<wh::wormnet::JoinedLobby> ewa;
    std::optional<wh::game::Match> match;
};

// How many recordings in the game folder's User\Games have `text` in their
// names.
std::size_t recordings_named(const GameWithRecordings& game, std::string_view text) {
    std::size_t count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(game.game.folder().root() / "User" / "Games")) {
        if (entry.path().filename().string().contains(text)) {
            ++count;
        }
    }

    return count;
}

// Only the game folder made here, which has no sounds, warned.
bool only_no_sounds(const wh::testing::CapturedLogs& logs) {
    return std::ranges::all_of(
        logs.warnings(), [](const wh::testing::Logged& warning) { return warning.text.starts_with("no menu sounds"); });
}

}  // namespace

TEST_CASE("a round the host of a game joined starts plays on a match's screen, and the lobby shows again after it",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinedRound joined;
    joined.start();
    CHECK(std::get<MatchScreen>(AppAccess::screen(joined.hosting.app)).match().online());
    CHECK(logged(joined.hosting.logs, "a round of the online match starts") == 1);
    wh::controls::Devices devices;
    REQUIRE(joined.play_both(devices));

    // The round ended on both: the app's lobby shows again, and is back on
    // the connection as Ewa calls her players back.
    REQUIRE(joined.ewa_end == wh::game::MatchEnd::ROUND_ENDED);
    CHECK(joined.ewa_ended.value().over.end == lobby::RoundEnd::NEXT_ROUND);
    CHECK(joined.hosting.page() == MenuPage::LOBBY);
    CHECK(logged(joined.hosting.logs, "a round of the game Garden is played") == 1);
    REQUIRE(joined.hosting.play([&] { return joined.garden.hosted.everyone_back(); }));
    CHECK(joined.garden.hosted.stage() == lobby::HostStage::END_SCREEN);
    CHECK_FALSE(AppAccess::toast(joined.hosting.app).shown());
    // The match goes on, so no team's statistics change.
    const auto saved_after_round_1 = wh::game::read_saved_teams(joined.game.game.folder().root());
    REQUIRE(saved_after_round_1.has_value());
    for (const wh::assets::Team& team : saved_after_round_1.value().teams) {
        CHECK(team.statistic(wh::assets::TeamStatistic::GAMES_LOST) == wh::assets::TeamStat{});
    }

    // The round is recorded, untagged while no second round is played.
    CHECK(recordings_named(joined.game, "[Online] ") == 1);
    CHECK(recordings_named(joined.game, "[Online Round") == 0);
    // Escape asks before the player leaves the game, and Escape again keeps
    // it.
    joined.hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(joined.hosting.page() == MenuPage::LOBBY);
    joined.hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(joined.hosting.page() == MenuPage::LOBBY);
}

TEST_CASE("a round of a game joined loads on WA's loading screen, set up already, its game kept meanwhile", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinedRound joined({.modern_loading = false});
    REQUIRE(joined.garden.hosted.start(ROUND_SEED));
    REQUIRE(joined.hosting.play(
        [&] { return std::holds_alternative<LoadingScreen>(AppAccess::screen(joined.hosting.app)); }));
    // The land is made before the loading screen shows: no Please wait box,
    // and the lobby's pages are gone before its first frame.
    CHECK_FALSE(std::get<LoadingScreen>(AppAccess::screen(joined.hosting.app)).shows_please_wait());
    CHECK_FALSE(AppAccess::ui(joined.hosting.app).shows(wh::rmlui::PageLayer::MENU));
    CHECK(logged(joined.hosting.logs, "a round of the online match starts") == 1);

    REQUIRE(joined.hosting.play(
        [&] { return std::holds_alternative<MatchScreen>(AppAccess::screen(joined.hosting.app)); }));
    CHECK(std::get<MatchScreen>(AppAccess::screen(joined.hosting.app)).match().online());
    // The game joined lived through the loading: its round is still the one
    // handed over.
    CHECK(joined.garden.hosted.round() != nullptr);
    CHECK_FALSE(AppAccess::toast(joined.hosting.app).shown());
}

TEST_CASE(
    "a round of a game joined in the modern way, once loaded, waits under the lobby until its host is told every "
    "percent, as on WA's loading screen",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinedRound joined;
    App& app = joined.hosting.app;
    const auto loading = [&app] { return std::get_if<LoadingScreen>(&AppAccess::screen(app)); };
    REQUIRE(joined.garden.hosted.start(ROUND_SEED));
    REQUIRE(joined.hosting.play([&loading] { return loading() != nullptr; }));
    REQUIRE(loading()->modern());
    // The lobby's pages stay, with the spinner in their corner.
    app.handle_events();
    REQUIRE(app.draw().has_value());
    CHECK(AppAccess::ui(app).shows(wh::rmlui::PageLayer::MENU));
    CHECK(spinner_shown(app));
    CHECK_FALSE(AppAccess::entrance(app).has_value());

    // Loaded with no time gone by, most of its percents still held back by
    // the pace: the round isn't taken, as its host would hear no more of
    // them once it is.
    REQUIRE(wh::test::until([&app, &loading] {
        app.handle_events();
        return loading() == nullptr || AppAccess::loading_ended(*loading());
    }));
    REQUIRE(loading() != nullptr);
    app.handle_events();
    CHECK(loading() != nullptr);

    // Once the pace has told them all, the lobby as it shows then opens
    // over the round, which plays beneath it.
    REQUIRE(joined.hosting.play([&app] { return std::holds_alternative<MatchScreen>(AppAccess::screen(app)); }));
    CHECK(std::get<MatchScreen>(AppAccess::screen(app)).match().online());
    CHECK(AppAccess::entrance(app).has_value());
    REQUIRE(app.draw().has_value());
    CHECK_FALSE(AppAccess::ui(app).shows(wh::rmlui::PageLayer::MENU));
    CHECK_FALSE(spinner_shown(app));
}

TEST_CASE("a round of a game joined in the modern way keeps its colour as it ends, and the lobby closes in over it",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinedRound joined;
    App& app = joined.hosting.app;
    joined.start();
    wh::controls::Devices devices;
    REQUIRE(joined.play_both(devices));
    REQUIRE(joined.ewa_ended.value().over.end == lobby::RoundEnd::NEXT_ROUND);

    // The round as it ended, in full colour where WA fades it to black,
    // under the lobby until the lobby has closed in over it.
    CHECK(joined.hosting.page() == MenuPage::LOBBY);
    REQUIRE(AppAccess::exit(app).has_value());
    CHECK_FALSE(one_colour(AppAccess::exit_picture(app)));
    REQUIRE(joined.hosting.play([&app] { return !AppAccess::exit(app).has_value(); }));
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(app.draw().has_value());
}

TEST_CASE("a quit while a round of a game joined loads ends the round once it is loaded, its recording saved",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinedRound joined;
    REQUIRE(joined.garden.hosted.start(ROUND_SEED));
    REQUIRE(joined.hosting.play(
        [&] { return std::holds_alternative<LoadingScreen>(AppAccess::screen(joined.hosting.app)); }));
    push(SDL_EVENT_QUIT);
    joined.hosting.frame();
    // The round ended as a quit during it would, its session before the
    // game's connections.
    CHECK(logged(joined.hosting.logs, "the round's recording is saved as ") == 1);
    CHECK(logged(joined.hosting.logs, "a round of the game Garden didn't end") == 1);
    REQUIRE(joined.hosting.run([&] { return !joined.hosting.app.running(); }));
}

TEST_CASE("a round of a game joined whose art doesn't load goes back as one that didn't end, and a toast says why",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinedRound joined;
    // The round's set-up reads Gfx.dir; its art Gfx0.dir.
    std::filesystem::remove(joined.game.game.folder().root() / "DATA" / "Gfx" / "Gfx0.dir");
    REQUIRE(joined.garden.hosted.start(ROUND_SEED));
    REQUIRE(joined.hosting.play([&] { return logged(joined.hosting.logs, "the round doesn't start: ") == 1; }));
    CHECK(logged(joined.hosting.logs, "the round doesn't start: DATA\\Gfx\\Gfx0.dir doesn't open") == 1);
    CHECK(logged(joined.hosting.logs, "a round of the game Garden didn't end") == 1);
    // The player is out of the game, and the toast says why.
    CHECK(logged(joined.hosting.logs, "out of the game Garden: DATA\\Gfx\\Gfx0.dir doesn't open") == 1);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(joined.hosting.app)));
    CHECK(AppAccess::toast(joined.hosting.app).shown());
    // Not a match of the app's own that doesn't start.
    CHECK(logged(joined.hosting.logs, "the match doesn't start") == 0);
}

TEST_CASE("the next round of a game joined goes on from the round before, whose recording takes its round", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr float MOVED = 40.0F;
    constexpr const char* LATE_TEXT = "typed as the round ended";

    JoinedRound joined;
    joined.start();
    wh::controls::Devices devices;
    // The app's round plays to its end, and the mouse moves and text is
    // typed after it, which no round reads.
    REQUIRE(joined.hosting.play([&] {
        joined.ewa_frame(devices);
        const auto* shown = std::get_if<MatchScreen>(&AppAccess::screen(joined.hosting.app));
        return shown != nullptr && shown->match().end().has_value();
    }));
    push_motion(MOVED, MOVED);
    push_text(LATE_TEXT);
    REQUIRE(joined.play_both(devices));
    REQUIRE(AppAccess::game_input(joined.hosting.app).devices().motion().dx != 0);
    REQUIRE(joined.ewa_ended.value().over.end == lobby::RoundEnd::NEXT_ROUND);
    REQUIRE(joined.hosting.play([&] { return joined.garden.hosted.everyone_back(); }));

    // Both ready again, and Ewa starts the next round: the app plays it on
    // from the round before.
    joined.match.reset();
    joined.ready_again();
    REQUIRE(joined.garden.hosted.start_next_round());
    // Loaded at once, before a frame of it reads the devices: what the round
    // before left unread is none of this one's.
    REQUIRE(joined.hosting.play(
        [&] { return std::holds_alternative<LoadingScreen>(AppAccess::screen(joined.hosting.app)); }));
    AppAccess::finish_loading(joined.hosting.app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(joined.hosting.app)));
    CHECK(AppAccess::game_input(joined.hosting.app).devices().motion() == wh::controls::PointerMotion{});
    wh::controls::Devices unread = AppAccess::game_input(joined.hosting.app).devices();
    CHECK_FALSE(unread.next_character().has_value());

    // Ewa's side hands its round over on its own timer, which may come
    // after the app's round shows.
    REQUIRE(joined.hosting.play([&] {
        return joined.garden.hosted.round() != nullptr &&
               std::holds_alternative<MatchScreen>(AppAccess::screen(joined.hosting.app));
    }));
    CHECK(logged(joined.hosting.logs, "a later round of an online match starts") == 1);
    // As the second round starts, the first's recording takes its round.
    CHECK(recordings_named(joined.game, "[Online] ") == 0);
    CHECK(recordings_named(joined.game, "[Online Round 1] ") == 1);
    CHECK(only_no_sounds(joined.hosting.logs));

    // The app quits during the second round, which saves its recording: it
    // is round 2's.
    push(SDL_EVENT_QUIT);
    joined.hosting.app.handle_events();
    CHECK(recordings_named(joined.game, "[Online Round 2] ") == 1);
    CHECK(recordings_named(joined.game, "[Online] ") == 0);
}

TEST_CASE("a game joined whose round ends the match adds a game lost to the app's team, and only to it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint8_t ONE_WIN = 1;
    JoinedRound joined({.wins = ONE_WIN});
    const auto saved_before = wh::game::read_saved_teams(joined.game.game.folder().root());
    REQUIRE(saved_before.has_value());
    joined.start();
    wh::controls::Devices devices;
    REQUIRE(joined.play_both(devices));

    // The round ended the match, the app's team losing it: the app's team,
    // and only its, adds a game lost to its saved statistics.
    REQUIRE(joined.ewa_ended.value().over.end == lobby::RoundEnd::MATCH_OVER);
    const auto saved = wh::game::read_saved_teams(joined.game.game.folder().root());
    REQUIRE(saved.has_value());
    REQUIRE(saved.value().teams.size() == 2);
    CHECK(saved.value().teams[0] == saved_before.value().teams[0]);
    const wh::assets::Team& own = saved.value().teams[1];
    CHECK(own.statistic(wh::assets::TeamStatistic::GAMES_LOST).multiplayer == 1);
    CHECK(own.statistic(wh::assets::TeamStatistic::GAMES_WON).multiplayer == 0);
    CHECK_FALSE(AppAccess::toast(joined.hosting.app).shown());
}

TEST_CASE("after a round of a game joined, its host's lobby again starts the match from its first round", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinedRound joined;
    joined.start();
    wh::controls::Devices devices;
    REQUIRE(joined.play_both(devices));
    REQUIRE(joined.ewa_ended.value().over.end == lobby::RoundEnd::NEXT_ROUND);
    REQUIRE(joined.hosting.play([&] { return joined.garden.hosted.everyone_back(); }));

    // Ewa goes back to the lobby rather than on to the next round. The round
    // took every ready flag on her side, so both ready again (the app's own
    // flag, still standing, takes two presses of F6), and she starts the game
    // again: the app plays its first round, not one going on from the round
    // before.
    joined.match.reset();
    REQUIRE(joined.garden.hosted.back_to_lobby());
    joined.ready_again();
    joined.start();
    CHECK(logged(joined.hosting.logs, "a round of the online match starts") == 2);
    CHECK(logged(joined.hosting.logs, "a later round of an online match starts") == 0);
    // A new match's first round: the last match's recording keeps its name.
    CHECK(recordings_named(joined.game, "[Online] ") == 1);
    CHECK(recordings_named(joined.game, "[Online Round") == 0);
}

TEST_CASE("a round of a game joined that reaches a step the sim doesn't do ends the join, and the toast says so",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinedRound joined;
    // The set-up's archive without the sprites, whose timings the sim's
    // animations run on: the round stops at its first step.
    joined.game.game.archive("DATA\\Gfx\\Gfx.dir", wh::match_setup::test::gfx_records());
    // Only the app's round is waited for: when the start reaches the app at
    // once, its round stops before Ewa's lobby hands hers over, at a look
    // 100 ms after the start.
    REQUIRE(joined.garden.hosted.start(ROUND_SEED));
    REQUIRE(joined.hosting.play(
        [&] { return std::holds_alternative<MatchScreen>(AppAccess::screen(joined.hosting.app)); }));
    REQUIRE(joined.hosting.play([&] {
        return std::holds_alternative<MenuScreen>(AppAccess::screen(joined.hosting.app)) &&
               joined.hosting.page() == MenuPage::JOIN_GAME;
    }));
    CHECK(logged(joined.hosting.logs, "a round of the game Garden didn't end") == 1);
    CHECK(logged(joined.hosting.logs,
                 "out of the game Garden: Something happened in it that WORMHEAD doesn't play yet.") == 1);
    CHECK(AppAccess::toast(joined.hosting.app).shown());
}

TEST_CASE("a round the app can't play ends the game joined, and the toast says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // No game folder: the round can't be set up here.
    HostingApp hosting;
    OthersGame garden(hosting);
    REQUIRE(garden.hosted.bring_team(0, stored_team("Robaki")));
    REQUIRE(garden.hosted.bring_team(1, stored_team("Wormy")));
    garden.hosted.lobby()->set_map(
        {.named = std::nullopt, .file = generated_map_file(), .oldest_version = -1, .fallback = {}});
    hosting.wormnet.game_lists["AnythingGoes"] = garden.listed("3410");
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return logged(hosting.logs, "in the game Garden of Ewa") == 1; }));
    REQUIRE(hosting.run([&] { return garden.hosted.players().size() == 2; }));
    hosting.keys({{SDL_SCANCODE_F6, SDLK_F6}});
    REQUIRE(hosting.run([&] {
        const auto players = garden.hosted.players();
        return players.size() == 2 && players[1].ready;
    }));
    REQUIRE(garden.hosted.press_ready());
    REQUIRE(garden.hosted.start(ROUND_SEED));

    // The round comes, and goes back as one that didn't end: the join ends,
    // the toast says why, and the WormNET page shows again.
    REQUIRE(hosting.play([&] { return hosting.page() == MenuPage::JOIN_GAME; }));
    CHECK(logged(hosting.logs, "the round doesn't start: the game's files don't set the round up") == 1);
    CHECK(AppAccess::toast(hosting.app).shown());
    // The toast's reason, which the line says.
    CHECK(logged(hosting.logs, "out of the game Garden: The game's files don't set the round up") == 1);
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(hosting.app)));
}

TEST_CASE(
    "F7 plays the round of the game hosted on a match's screen, the lobby shows again after it, and its Back to "
    "the lobby ends the match",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostedRound hosted;
    CHECK(logged(hosted.hosting.logs, "a round of the online match starts") == 1);

    // Ewa quits a second in, through her match's Escape menu: her round ends
    // uncounted, and the app's goes on to its end, its team the one left.
    wh::controls::Devices devices;
    constexpr std::int32_t WIDTH = 640;
    constexpr std::int32_t HEIGHT = 480;
    REQUIRE(hosted.match.value().show(WIDTH, HEIGHT, {}));
    hosted.play_a_second(devices);
    quit_through_menu(
        [&] {
            devices.apply(wh::controls::KeyEvent{.key = Key::ESCAPE, .down = true});
            hosted.a_frame(devices);
            devices.apply(wh::controls::KeyEvent{.key = Key::ESCAPE, .down = false});
        },
        [&](std::int32_t dy) {
            devices.apply(wh::controls::PointerMotion{.dx = 0, .dy = dy});
            devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = true});
            hosted.a_frame(devices);
            devices.apply(wh::controls::PointerButtonEvent{.button = wh::controls::MouseButton::LEFT, .down = false});
            hosted.a_frame(devices);
        },
        [&] { return hosted.match->escape_menu(); });
    REQUIRE(hosted.play_both(devices));
    CHECK(hosted.hosting.page() == MenuPage::LOBBY);
    CHECK(logged(hosted.hosting.logs, "a round of the game Ola's game is played") == 1);
    CHECK_FALSE(AppAccess::toast(hosted.hosting.app).shown());

    // Ewa's quit ended her game, so everyone is back: from her team, down
    // past the host's row, its ready switch and START, Back to the lobby
    // ends the match.
    REQUIRE(hosted.hosting.play([&] { return hosted.ewa->gone(); }));
    constexpr int FRAMES = 10;
    int frames = 0;
    REQUIRE(hosted.hosting.play([&] { return ++frames == FRAMES; }));
    // Escape asks before the game closes, and Escape again keeps it.
    hosted.hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosted.hosting.page() == MenuPage::LOBBY);
    hosted.hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosted.hosting.page() == MenuPage::LOBBY);
    hosted.hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN},
                         {SDL_SCANCODE_DOWN, SDLK_DOWN},
                         {SDL_SCANCODE_DOWN, SDLK_DOWN},
                         {SDL_SCANCODE_DOWN, SDLK_DOWN},
                         {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    CHECK(logged(hosted.hosting.logs, "the game Ola's game goes back to the lobby") == 1);
    CHECK(only_no_sounds(hosted.hosting.logs));
}

TEST_CASE("Escape in the round of the game hosted quits it: the game closes, and a toast says so", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostedRound hosted;
    // A second in, Quit in the app's match's Escape menu, which over a
    // network quits the round.
    wh::controls::Devices devices;
    hosted.play_a_second(devices);
    quit_through_menu(
        [&] {
            push_key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE, true);
            hosted.a_frame(devices);
            push_key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE, false);
        },
        [&](std::int32_t dy) {
            push_motion(0.0F, static_cast<float>(dy));
            push_button(true);
            hosted.a_frame(devices);
            push_button(false);
            hosted.a_frame(devices);
            restore_windows();
        },
        [&] {
            const auto* shown = std::get_if<MatchScreen>(&AppAccess::screen(hosted.hosting.app));
            return shown == nullptr ? wh::game::EscapeMenuShown::NONE : shown->match().escape_menu();
        });
    // The round's screen stays until the quit ended the round.
    std::optional<wh::game::MatchEnd> ended_as_left;
    REQUIRE(hosted.hosting.play([&] {
        hosted.match->advance(hosted.hosting.now_ms, devices);
        const auto* shown = std::get_if<MatchScreen>(&AppAccess::screen(hosted.hosting.app));
        if (shown != nullptr) {
            ended_as_left = shown->match().end();
        }
        return shown == nullptr;
    }));
    CHECK(ended_as_left.has_value());

    // The round didn't end: the game closes, and the WormNET page shows again.
    CHECK(hosted.hosting.page() == MenuPage::JOIN_GAME);
    CHECK(logged(hosted.hosting.logs, "a round of the game Ola's game didn't end") == 1);
    CHECK(AppAccess::toast(hosted.hosting.app).shown());
    REQUIRE(hosted.play_both(devices));
    REQUIRE(hosted.hosting.run([&] { return hosted.ewa->gone(); }));
    // On its way to Quit the pointer pressed Minimise, which asked the app to
    // minimise its window; a video driver that can't says so.
    constexpr std::string_view NOT_MINIMISED = "the window doesn't minimise";
    CHECK(std::ranges::all_of(hosted.hosting.logs.warnings(), [&](const wh::testing::Logged& warning) {
        return warning.text.starts_with("no menu sounds") || warning.text.starts_with(NOT_MINIMISED);
    }));
}

TEST_CASE("a quit while the game hosted plays a round ends it first, and closes the game", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostedRound hosted;
    push(SDL_EVENT_QUIT);
    hosted.hosting.frame();
    CHECK(logged(hosted.hosting.logs, "a round of the game Ola's game didn't end") == 1);
    REQUIRE(hosted.hosting.run([&] { return !hosted.hosting.app.running(); }));
    CHECK(logged(hosted.hosting.logs, "the game Ola's game closes") == 1);
}

TEST_CASE("a round the app can't play closes the game it hosts, and a toast says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // No game folder: the round can't be set up here.
    HostingApp hosting;
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    LobbyPlayer& ewa = hosting.join_locally("Ewa");
    REQUIRE(hosting.run([&] { return ewa.client().step() == lobby::Step::LOBBY; }));
    REQUIRE(ewa.client().bring_team(0, stored_team("Robaki")));
    REQUIRE(hosting.run([&] { return ewa.client().can_press_ready(); }));
    REQUIRE(ewa.client().press_ready());
    hosting.keys({{SDL_SCANCODE_F6, SDLK_F6}});
    REQUIRE(hosting.run([&] { return ewa.client().own_ready() && ewa.client().rows()[0][lobby::row::READY] != 0; }));

    // F7: the round comes, and goes back as one that didn't end; the game
    // closes, and the WormNET page shows again with a toast that says why.
    hosting.keys({{SDL_SCANCODE_F7, SDLK_F7}});
    REQUIRE(hosting.play([&] { return hosting.page() == MenuPage::JOIN_GAME; }));
    CHECK(logged(hosting.logs, "the round doesn't start: the game's files don't set the round up") == 1);
    CHECK(logged(hosting.logs, "a round of the game Ola's game didn't end") == 1);
    CHECK(AppAccess::toast(hosting.app).shown());
    // The toast's reason, which the line says.
    const std::string reason = "The game's files don't set the round up";
    CHECK(logged(hosting.logs, "the game Ola's game closed as its round couldn't be played: " + reason) == 1);
    REQUIRE(hosting.run([&] { return ewa.gone(); }));
}

TEST_CASE("the name and the password typed on Host a game are the game's", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    hosting.host_a_game();
    // Up from HOST GAME is Rules, over it the WormNAT2 switch, over that the
    // password's field, and over that the name's, which has the name offered
    // in it.
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}});
    push_text("secret");
    hosting.frame();
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}});
    push_text("!");
    hosting.frame();
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_DOWN, SDLK_DOWN},
                  {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return hosting.page() == MenuPage::LOBBY; }));
    REQUIRE(hosting.run([&] { return !hosting.wormnet.game_asked.empty(); }));
    const std::string& created = hosting.wormnet.game_asked.front();
    CHECK(created.starts_with("Cmd=Create&Name=Ola%12s\xA0game!&"));
    CHECK(created.contains("&Pwd=1&"));
    LobbyPlayer& ewa = hosting.join("Ewa", "secret");
    REQUIRE(hosting.run([&] { return ewa.client().step() == wh::protocol::lobby::Step::LOBBY; }));
}

TEST_CASE("a game folder whose WA.exe holds no built-in schemes hosts no game and joins none, and a toast says why",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TempFolder folder("wh-app-core-tests");
    REQUIRE(wh::filesystem::GameFolder(folder.root()).write("WA.exe", wh::assets::test::weapon_icons_program()));
    wh::test::write_button_sounds(folder.root());
    Settings settings;
    settings.game.folder = folder.root();
    HostingApp hosting(std::nullopt, settings);

    SECTION("Host a game") {
        hosting.host_a_game();
        hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
        for (int frame = 0; frame < 5; ++frame) {
            hosting.frame();
        }

        CHECK(hosting.page() == MenuPage::HOST_GAME);
        CHECK(AppAccess::toast(hosting.app).shown());
        CHECK(logged(hosting.logs, "the game isn't hosted: The game folder's WA.exe holds no built-in schemes") == 1);
        CHECK(hosting.wormnet.game_asked.empty());
    }

    SECTION("Join") {
        hosting.light_the_game();
        hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
        CHECK(hosting.page() == MenuPage::JOIN_GAME);
        CHECK(AppAccess::toast(hosting.app).shown());
        CHECK(logged(hosting.logs, "couldn't join the game ") == 1);
    }
}

TEST_CASE("a quit while hosting closes the game, and the app runs until WormNET took it off", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    HostingApp hosting;
    hosting.host_a_game();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return hosting.page() == MenuPage::LOBBY; }));
    REQUIRE(hosting.run([&] { return !hosting.wormnet.game_asked.empty(); }));

    // Stopping, the app takes no input, from what came after the quit in
    // its own frame on: Escape and Enter don't go back to Host a game and
    // host another game.
    push(SDL_EVENT_QUIT);
    press(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    hosting.frame();
    CHECK(hosting.app.running());
    CHECK(hosting.page() == MenuPage::LOBBY);
    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    CHECK(hosting.page() == MenuPage::LOBBY);
    REQUIRE(hosting.run([&] { return !hosting.app.running(); }));
    REQUIRE(hosting.wormnet.game_asked.size() == 2);
    CHECK(hosting.wormnet.game_asked.back().starts_with("Cmd=Close&GameID=3410&"));
}

TEST_CASE("a quit while hosting takes the window off the screen and stops the music, and the app paces its frames",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const TempFolder temp("wh-app-core-tests");
    write_menu_music(temp.root());
    // A game is hosted only with the game's built-in schemes.
    REQUIRE(wh::filesystem::GameFolder(temp.root()).write("WA.exe", wh::assets::test::game_program()));
    const std::filesystem::path device = temp.root() / "device";
    bool opened = false;
    {
        const DiskAudio disk(device);
        Settings settings;
        settings.game.folder = temp.root();
        // The music plays though the window never has the keyboard.
        settings.sound.in_background = true;
        HostingApp hosting(std::nullopt, settings);
        opened = audio_driver() == "disk";
        // Shown only where no one sees it.
        const bool shown = video_driver() == "offscreen";
        if (shown) {
            REQUIRE(SDL_ShowWindow(app_window()));
        }

        hosting.host_a_game();
        hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(hosting.run([&] { return !hosting.wormnet.game_asked.empty(); }));
        disk.let_play();
        // With V-sync on, the screen's refresh paces the frames.
        CHECK_FALSE(hosting.app.next_frame_ns(0).has_value());

        push(SDL_EVENT_QUIT);
        hosting.frame();
        REQUIRE(hosting.app.running());
        if (shown) {
            CHECK((SDL_GetWindowFlags(app_window()) & SDL_WINDOW_HIDDEN) != 0);
        }
        // Nothing is drawn now, so the app paces its frames itself.
        CHECK(hosting.app.next_frame_ns(0).has_value());
        disk.let_play();
        REQUIRE(hosting.run([&] { return !hosting.app.running(); }));
    }

    if (!opened) {
        SKIP("no disk audio driver");
    }

    // The music, then silence from the quit on.
    const Heard heard = heard_in(device);
    const std::int16_t music = music_level_at(Settings::Sound::DEFAULT_VOLUME, temp.root(), wh::sound::SOUND_RATE);
    CHECK(heard.sounds == std::vector{music});
    CHECK(heard.last == 0);
}

TEST_CASE("a game the app can't open says why on a toast, and stays on Host a game", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Nobody listens where the proxy is asked.
    HostingApp hosting(wh::test::free_port());
    hosting.host_a_game();
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::HOST_GAME);
    REQUIRE(hosting.run([&] { return AppAccess::toast(hosting.app).shown(); }));
    CHECK(logged(hosting.logs, "the game Ola's game didn't open: Can't reach the WormNAT2 proxy.") == 1);
    CHECK(hosting.wormnet.game_asked.empty());
    CHECK(hosting.page() == MenuPage::HOST_GAME);
    CHECK_FALSE(AppAccess::ui(hosting.app).box("menu", "host-opening-window").has_value());
    CHECK(MenuScreen::focused(AppAccess::ui(hosting.app)) == "host-open");

    hosting.keys({{SDL_SCANCODE_ESCAPE, SDLK_ESCAPE}});
    CHECK(hosting.page() == MenuPage::JOIN_GAME);
}

TEST_CASE("a screen row of Settings > Controls takes a key with Shift held, and Ctrl alone let go before a key",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::controls::Action;
    using wh::controls::Modifier;
    using wh::controls::Trigger;
    // From Match setup two tabs along is Settings, whose fifth section is
    // Controls; the screen's first row, Detail level, is 22 rows down, past
    // the keys no press changes.
    constexpr int SECTIONS_TO_CONTROLS = 4;
    constexpr int ROWS_TO_SCREEN = 22;
    App app = hidden_app();
    app.handle_events();
    REQUIRE(app.draw().has_value());
    key_on(app, SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    key_on(app, SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    for (int section = 0; section < SECTIONS_TO_CONTROLS; ++section) {
        key_on(app, SDL_SCANCODE_E, SDLK_E);
    }

    for (int row = 0; row < ROWS_TO_SCREEN; ++row) {
        key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    }

    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    push_key(SDL_SCANCODE_LSHIFT, SDLK_LSHIFT, true);
    push_key(SDL_SCANCODE_DELETE, SDLK_DELETE, true);
    push_key(SDL_SCANCODE_DELETE, SDLK_DELETE, false);
    push_key(SDL_SCANCODE_LSHIFT, SDLK_LSHIFT, false);
    app.handle_events();
    const auto& bindings = app.settings().controls.bindings;
    CHECK(bindings.triggers(Action::CYCLE_BACKGROUND).front() ==
          Trigger{.control = Key::DELETE_FORWARD, .shift = Modifier::DOWN, .ctrl = Modifier::UP, .alt = Modifier::UP});
    // Energy bars gave it up.
    CHECK(bindings.triggers(Action::TOGGLE_ENERGY_BARS).empty());

    // Asked again, Ctrl let go before any key is Ctrl alone.
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    push_key(SDL_SCANCODE_RCTRL, SDLK_RCTRL, true);
    push_key(SDL_SCANCODE_RCTRL, SDLK_RCTRL, false);
    app.handle_events();
    CHECK(bindings.triggers(Action::CYCLE_BACKGROUND).front() == Trigger{.control = Key::RIGHT_CTRL});
}

namespace {

// The app on Match setup with two teams, the game folder's, the scheme
// "Short", whose rounds end in their first turn, and the map library's first
// map, whose land builds far quicker than a random map's, which each round
// would build again. The map and the scheme are set as the Map library and
// the scheme stepper set them, without their pages, which the cases
// here don't test. A team takes the match with `wins`.
App short_rounds_ready(const GameWithRecordings& game, std::uint8_t wins = 2) {
    // The land is the library map's file; the seed is the match's rolling
    // seed and where the objects fall. The Map library would draw one each
    // run. A fixed one keeps the run the same each time, and these cases
    // test the rounds, not where the objects fall or what the match rolls.
    constexpr std::uint32_t MAP_SEED = 7;
    const std::string_view library_map = wh::game::library_maps().front();
    wh::testing::install_library_map(game.game, library_map);
    lobby::SchemeBody scheme = short_round_scheme();
    scheme.at(std::to_underlying(SchemeOption::NUMBER_OF_WINS)) = wins;
    REQUIRE(wh::game::save_user_scheme(game.game.folder().root(), "Short", wh::game::MatchScheme(-1, true, scheme))
                .has_value());
    App app = ready_to_start(game, game.settings());
    AppAccess::choose_map_and_scheme(app, wh::game::LibraryMap{.name = std::string(library_map), .seed = MAP_SEED},
                                     wh::game::MatchScheme::from_file("Short", scheme));
    REQUIRE(menu_of(app).choices().scheme.name() == "Short");
    return app;
}

// F5 on Match setup: the match's round, or its next, played to its end from
// `now_ms` of the app's time on, and left for Match setup. The app's time it
// ended at.
std::uint64_t play_offline_round(App& app, std::uint64_t now_ms) {
    constexpr std::uint64_t MOST_TIME_MS = 60ULL * 1000;
    constexpr std::uint64_t BIG_STEP_MS = FrameClock::MOST_GAP_MS / FrameClock::FRAME_MS * FrameClock::FRAME_MS;

    const wh::game::Match& match = start_match(app);
    const std::uint64_t until = now_ms + MOST_TIME_MS;
    for (; now_ms <= until && !match.end(); now_ms += BIG_STEP_MS) {
        app.advance(now_ms);
    }

    REQUIRE(match.end() == wh::game::MatchEnd::ROUND_ENDED);
    app.handle_events();
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    REQUIRE(menu_of(app).page() == MenuPage::MATCH_SETUP);
    return now_ms;
}

}  // namespace

TEST_CASE("an offline round that doesn't end the match shows Match setup in its round-over mode, which keeps the match",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = short_rounds_ready(game);
    const wh::testing::CapturedLogs logs;
    std::ignore = play_offline_round(app, 0);

    // Round 1 is over: a team won it, which counts, and the scheme needs two.
    REQUIRE(menu_of(app).rounds().has_value());
    const wh::app::MatchRounds rounds = menu_of(app).rounds().value();
    CHECK(rounds.played.count == 1);
    CHECK_FALSE(rounds.played.match_over);
    CHECK(rounds.played.needed == 2);
    CHECK(rounds.played.winner >= 0);
    REQUIRE(rounds.wins.size() == 2);
    CHECK(rounds.wins[0] + rounds.wins[1] == 1);
    CHECK(logged(logs, "round 1 of the offline match is over") == 1);
    CHECK(recordings_named(game, "[Offline] 1-UP, 2-UP") == 1);

    // Nothing of the match changes. Between rounds Q leaves START lit, so the
    // arrow reaches no setting; menu_screen_tests pins the lock itself.
    const std::string scheme = menu_of(app).choices().scheme.name();
    key_on(app, SDL_SCANCODE_Q, SDLK_Q);
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    CHECK(menu_of(app).choices().scheme.name() == scheme);

    // Nor is Match setup left for another tab, where a recording played
    // would lose the match.
    key_on(app, SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    CHECK(menu_of(app).page() == MenuPage::MATCH_SETUP);
    CHECK(menu_of(app).rounds().has_value());
}

TEST_CASE("an offline match ended between its rounds starts again from its first round", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = short_rounds_ready(game);
    const wh::testing::CapturedLogs logs;
    std::ignore = play_offline_round(app, 0);
    REQUIRE(menu_of(app).rounds().has_value());
    REQUIRE_FALSE(menu_of(app).rounds().value().played.match_over);

    // Escape lights End the match, and Escape again ends it: Match setup is
    // its own again, and F5 starts a match from its first round.
    key_on(app, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    CHECK(menu_of(app).rounds().has_value());
    CHECK(menu_of(app).page() == MenuPage::MATCH_SETUP);
    key_on(app, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    CHECK_FALSE(menu_of(app).rounds().has_value());
    CHECK(menu_of(app).page() == MenuPage::MATCH_SETUP);
    std::ignore = start_match(app);
    CHECK(logged(logs, "a match of 2 teams starts") == 2);
    CHECK(logged(logs, "round 2 of 2 teams starts") == 0);
}

TEST_CASE("an offline match's next round goes on from Match setup, and the first round's recording takes its round",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = short_rounds_ready(game);
    const wh::testing::CapturedLogs logs;
    std::ignore = play_offline_round(app, 0);
    REQUIRE(menu_of(app).rounds().has_value());
    REQUIRE_FALSE(menu_of(app).rounds().value().played.match_over);
    CHECK(recordings_named(game, "[Offline] 1-UP, 2-UP") == 1);

    // F5 starts the next round, from the round before, and the first round's
    // recording is named for its round as the second starts.
    std::ignore = start_match(app);
    CHECK(logged(logs, "round 2 of 2 teams starts") == 1);
    CHECK(logged(logs, "a match of 2 teams starts") == 1);
    CHECK(recordings_named(game, "[Offline] 1-UP, 2-UP") == 0);
    CHECK(recordings_named(game, "[Offline Round 1] 1-UP, 2-UP") == 1);
}

TEST_CASE("an offline match is over once a team has its wins: START plays no round, and Escape leaves the match",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint8_t ONE_WIN = 1;
    const GameWithRecordings game;
    App app = short_rounds_ready(game, ONE_WIN);
    const wh::testing::CapturedLogs logs;
    std::ignore = play_offline_round(app, 0);

    // The match is over, a team with the one win it needed.
    REQUIRE(menu_of(app).rounds().has_value());
    const wh::app::MatchRounds rounds = menu_of(app).rounds().value();
    REQUIRE(rounds.played.match_over);
    CHECK(rounds.played.needed == 1);
    CHECK(std::ranges::max(rounds.wins) == 1);
    CHECK(logged(logs, "round 1 of the offline match is over, and the match with it") == 1);
    // Its teams' statistics are saved: the winner's game won, the other's
    // game lost.
    const auto saved = wh::game::read_saved_teams(game.game.folder().root());
    REQUIRE(saved.has_value());
    const auto games = [&](wh::assets::TeamStatistic statistic) {
        return std::ranges::count_if(saved.value().teams, [&](const wh::assets::Team& team) {
            return team.statistic(statistic).multiplayer == 1;
        });
    };
    CHECK(games(wh::assets::TeamStatistic::GAMES_WON) == 1);
    CHECK(games(wh::assets::TeamStatistic::GAMES_LOST) == 1);

    // F5 starts no round once the match is over; Escape goes back to Match
    // setup's own, as BACK TO MATCH SETUP does.
    press(SDL_SCANCODE_F5, SDLK_F5);
    app.handle_events();
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    key_on(app, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    CHECK_FALSE(menu_of(app).rounds().has_value());
    CHECK(menu_of(app).page() == MenuPage::MATCH_SETUP);
}

TEST_CASE("an offline match over whose teams' statistics can't be saved says why", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint8_t ONE_WIN = 1;
    const GameWithRecordings game;
    App app = short_rounds_ready(game, ONE_WIN);
    save_teams(game, {"1-UP", "2-UP", "Theirs"});
    const wh::testing::CapturedLogs logs;
    std::ignore = play_offline_round(app, 0);
    REQUIRE(menu_of(app).rounds().value().played.match_over);
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the teams' statistics aren't saved: User\\Teams\\WG.WGT changed since it was read") == 1);
    // The file is read again, and the match's saved teams go: their slots
    // may name other teams now.
    CHECK(logged(logs, "User\\Teams\\WG.WGT is read again") == 1);
    CHECK(menu_of(app).choices().teams.teams().empty());
    // Match setup lists no saved teams, and the app holds none: Add a team
    // reads the file as it is now when it opens, as it reads a file the app
    // doesn't hold.
    CHECK(menu_of(app).saved_teams().empty());
    CHECK_FALSE(AppAccess::holds_team_store(app));
}

TEST_CASE("the Please wait box gives the keys back to the menu as it goes", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GameWithRecordings game;
    App app = on_replays(with_wa_loading_screen(game.settings()));
    REQUIRE(app.draw().has_value());
    std::promise<void> set_up;
    const std::shared_future<void> may_set_up = set_up.get_future().share();
    AppAccess::load_match(
        app,
        [may_set_up](const wh::game::MatchLoadSteps& /*steps*/) -> std::expected<wh::game::Match, std::string> {
            may_set_up.wait();
            return std::unexpected("its land doesn't read");
        },
        {.replay_row = std::size_t{0}});
    // Held while the land is made, as on a busy machine: the box shows.
    app.handle_events();
    REQUIRE(AppAccess::ui(app).shows(wh::rmlui::PageLayer::DIALOG));
    set_up.set_value();
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK_FALSE(AppAccess::ui(app).shows(wh::rmlui::PageLayer::DIALOG));
    app.advance(0);
    app.advance(wh::app::Toast::SHOWN_MS);
    REQUIRE_FALSE(AppAccess::toast(app).shown());

    // Enter reaches the row lit before, which says again why it doesn't
    // play.
    press(SDL_SCANCODE_RETURN, SDLK_RETURN);
    app.handle_events();
    CHECK(AppAccess::toast(app).shown());
}

TEST_CASE(
    "a simultaneous online round shows its status in the match and reports HOST_LOST on a toast when the host "
    "disconnects",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const auto rules = wh::assets::write_wormhead_rules({.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS,
                                                         .turn_end = wh::assets::WormheadTurnEndPolicy::SETTLE});
    REQUIRE(rules.has_value());
    JoinedRound round({.modern_loading = false, .wormhead_rules = *rules});
    round.start();
    round.hosting.app.advance(round.hosting.now_ms);
    CHECK(MatchAccess::wormhead_phase(std::get<MatchScreen>(AppAccess::screen(round.hosting.app)).match())
              .starts_with("Recording"));

    // Close the host's side of the session so the client hits HOST_LOST.
    round.match.reset();
    round.hosting.games.clear();
    round.garden.hosted.close();
    REQUIRE(
        round.hosting.play([&] { return std::holds_alternative<MenuScreen>(AppAccess::screen(round.hosting.app)); }));
    REQUIRE(round.hosting.run([&] { return AppAccess::toast(round.hosting.app).shown(); }));
    REQUIRE(round.hosting.app.draw().has_value());
    CHECK(shown_words(AppAccess::ui(round.hosting.app), "toast", "toast-heading") == "You're out of the game");
    CHECK(shown_words(AppAccess::ui(round.hosting.app), "toast", "toast-reason") ==
          "The round with the host ended early. It wasn't counted.");
}

namespace {

// A simultaneous online round of the app and two others, all on this machine:
// the app in Ewa's game Garden with its team, Ewa only watching, and Bob with
// Krety. Their matches are played by `ewa_match` and `bob_match`, which have
// committed nothing to the round already.
struct RoundOfThree {
    RoundOfThree()
        : hosting{std::nullopt, with_wa_loading_screen(game.settings())}
        , garden(hosting, std::nullopt,
                 wh::assets::write_wormhead_rules({.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS,
                                                   .turn_end = wh::assets::WormheadTurnEndPolicy::SETTLE})
                     .value()) {
        save_teams(game, {"1-UP", "2-UP"});
        install_image_landscapes(game);
        lobby::Host& host = *garden.hosted.lobby();
        lobby::SchemeBody scheme = short_round_scheme();
        scheme.at(std::to_underlying(SchemeOption::NUMBER_OF_WINS)) = 1;
        REQUIRE(host.set_scheme({.builtin = -1, .modified = true, .body = scheme}));
        const std::string_view landscape = wh::assets::image_landscapes().front().name;
        host.set_map({.named = lobby::named_map(landscape, wh::assets::named_map_cavern(landscape)),
                      .file = {},
                      .oldest_version = -1,
                      .fallback = {}});

        // The app joins first, so it sits in row 1.
        hosting.wormnet.game_lists["AnythingGoes"] = garden.listed("3410");
        hosting.light_the_game();
        hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(hosting.run([&] { return logged(hosting.logs, "in the game Garden of Ewa") == 1; }));
        constexpr int FRAMES = 20;
        for (int frame = 0; frame < FRAMES; ++frame) {
            hosting.frame();
        }
        hosting.keys(
            {{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RIGHT, SDLK_RIGHT}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(hosting.page() == MenuPage::ADD_TEAM);
        hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
        REQUIRE(hosting.run([&] { return garden.hosted.teams().size() == 1; }));

        bob.emplace(
            wh::wormnet::JoinedLobbyOptions{.address = "127.0.0.1",
                                            .port = garden.port,
                                            .join = {.nick = "Bob",
                                                     .game_id = "3410",
                                                     .password = std::nullopt,
                                                     .flag = 1,
                                                     .version = {},
                                                     .seed = ROUND_SEED + 1,
                                                     .plays_wormhead_rules = wh::match_setup::plays_wormhead_rules}},
            hosting.schemes, static_cast<std::int64_t>(hosting.now_ms));
        hosting.joined.push_back(&bob.value());
        REQUIRE(hosting.run([&] { return bob->step() == lobby::Step::LOBBY; }));
        REQUIRE(bob->bring_team(0, stored_team("Krety")));
        REQUIRE(hosting.run([&] { return garden.hosted.teams().size() == 2 && bob->ready_takes(); }));
        REQUIRE(bob->press_ready());
        hosting.keys({{SDL_SCANCODE_F6, SDLK_F6}});
        REQUIRE(hosting.run([&] {
            const auto players = garden.hosted.players();
            return players.size() == 3 && players[1].ready && players[2].ready;
        }));
        REQUIRE(garden.hosted.press_ready());
        REQUIRE(garden.hosted.start(ROUND_SEED));
        REQUIRE(hosting.play([&] {
            return garden.hosted.round() != nullptr && bob->round() != nullptr &&
                   std::holds_alternative<MatchScreen>(AppAccess::screen(hosting.app));
        }));

        ewa_match.emplace(round_match(*garden.hosted.round(), game));
        bob_match.emplace(round_match(*bob.value().round(), game));
        // On their machines the matches are shown too, which their rounds wait for.
        constexpr std::int32_t OTHERS_WIDTH = 320;
        constexpr std::int32_t OTHERS_HEIGHT = 240;
        for (wh::game::Match* const match : {&ewa_match.value(), &bob_match.value()}) {
            match->set_backend(wh::game::DrawBackend::CPU);
            REQUIRE(match->show(OTHERS_WIDTH, OTHERS_HEIGHT, {}));
        }

        REQUIRE(MatchAccess::rounds(ewa_match.value()).submit_online_round({.team = 0, .frames = {}}).has_value());
        REQUIRE(MatchAccess::rounds(bob_match.value()).submit_online_round({.team = 0, .frames = {}}).has_value());
    }

    // The others' matches go on to the app's time. Once `bob_leaves`, his link
    // is lost as soon as the turns are to be shown.
    void play_others(bool bob_leaves) {
        ewa_match.value().advance(hosting.now_ms, ewa_devices);
        if (bob_match) {
            bob_match.value().advance(hosting.now_ms, bob_devices);
        }

        if (bob_leaves && bob_match &&
            MatchAccess::rounds(ewa_match.value()).online_round_phase() ==
                wh::protocol::session::RoundPhase::REVEALING) {
            bob_match.reset();
            hosting.joined.clear();
            bob.reset();
        }
    }

    // The start of everybody's turn, which the others hear of.
    void play_a_moment() {
        constexpr std::uint64_t MOMENT_MS = 500;
        const std::uint64_t until_ms = hosting.now_ms + MOMENT_MS;
        REQUIRE(hosting.play([&] {
            play_others(false);
            return hosting.now_ms >= until_ms;
        }));
    }

    // A frame's time in which the app stands still.
    void frame_without_app(bool bob_leaves) {
        hosting.now_ms += FrameClock::FRAME_MS;
        garden.hosted.update(static_cast<std::int64_t>(hosting.now_ms));
        if (bob) {
            bob->update(static_cast<std::int64_t>(hosting.now_ms));
        }

        play_others(bob_leaves);
    }

    // What the app's toasts say from now on, until none has shown for as long
    // as one does, with how long each showed, to a LOOK_EVERY_MS.
    struct Said {
        std::string heading;
        std::uint64_t shown_ms = 0;
    };

    static constexpr std::uint64_t LOOK_EVERY_MS = 500;

    std::vector<Said> read_toasts() {
        std::vector<Said> said;
        std::uint64_t quiet_ms = 0;
        while (quiet_ms < wh::app::Toast::SHOWN_MS) {
            const std::uint64_t until_ms = hosting.now_ms + LOOK_EVERY_MS;
            REQUIRE(hosting.play([&] {
                play_others(false);
                return hosting.now_ms >= until_ms;
            }));
            if (!AppAccess::toast(hosting.app).shown()) {
                quiet_ms += LOOK_EVERY_MS;
                continue;
            }

            quiet_ms = 0;
            REQUIRE(hosting.app.draw().has_value());
            const std::string heading =
                shown_words(AppAccess::ui(hosting.app), "toast", "toast-heading").value_or(std::string());
            if (said.empty() || said.back().heading != heading) {
                said.push_back({.heading = heading});
            }

            said.back().shown_ms += LOOK_EVERY_MS;
        }

        return said;
    }

    const GameWithRecordings game;
    HostingApp hosting;
    OthersGame garden;
    std::optional<wh::wormnet::JoinedLobby> bob;
    std::optional<wh::game::Match> ewa_match;
    std::optional<wh::game::Match> bob_match;
    wh::controls::Devices ewa_devices;
    wh::controls::Devices bob_devices;
};

}  // namespace

TEST_CASE("a match-ending peer fault in a simultaneous online round shows its toast once for its full duration",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    RoundOfThree round;
    HostingApp& hosting = round.hosting;
    bool toast_was_shown = false;
    std::size_t toast_show_count = 0;
    std::uint64_t toast_shown_at_ms = 0;
    std::uint64_t toast_hidden_at_ms = 0;
    std::optional<std::string> toast_heading;
    std::optional<std::string> toast_name;
    std::optional<std::string> toast_reason;
    const auto pump_peers = [&] {
        // Bob leaves mid-reveal, so Ewa marks Bob disconnected and the play-out
        // surrenders Krety.
        round.play_others(true);
        const bool toast_now = AppAccess::toast(hosting.app).shown();
        if (toast_now && !toast_was_shown) {
            ++toast_show_count;
            toast_shown_at_ms = hosting.now_ms;
            CHECK(MatchAccess::wormhead_phase(std::get<MatchScreen>(AppAccess::screen(hosting.app)).match()).empty());
            REQUIRE(hosting.app.draw().has_value());
            toast_heading = shown_words(AppAccess::ui(hosting.app), "toast", "toast-heading");
            toast_name = shown_words(AppAccess::ui(hosting.app), "toast", "toast-name");
            toast_reason = shown_words(AppAccess::ui(hosting.app), "toast", "toast-reason");
        } else if (!toast_now && toast_was_shown) {
            toast_hidden_at_ms = hosting.now_ms;
        }
        toast_was_shown = toast_now;
    };

    REQUIRE(hosting.play([&] {
        pump_peers();
        return std::holds_alternative<MenuScreen>(AppAccess::screen(hosting.app));
    }));
    REQUIRE_FALSE(round.bob_match);
    CHECK(toast_show_count == 1);
    CHECK(toast_heading == "Player left the round");
    CHECK(toast_name == "Bob");
    CHECK(toast_reason == "Disconnected before the round finished.");
    // The match-end fade lasts longer than Toast::SHOWN_MS (4 s), so the toast
    // runs its full duration during play-out and does not re-fire on return to
    // the menu.
    CHECK(toast_hidden_at_ms >= toast_shown_at_ms + wh::app::Toast::SHOWN_MS);
    CHECK_FALSE(AppAccess::toast(hosting.app).shown());
    for (int frame = 0; frame < 5; ++frame) {
        hosting.frame();
    }
    CHECK_FALSE(AppAccess::toast(hosting.app).shown());
}

TEST_CASE("notices of an online round that come together show one after another", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    RoundOfThree round;
    HostingApp& hosting = round.hosting;
    round.play_a_moment();
    // The app stands still until the round went on without it, and without Bob,
    // who left.
    constexpr std::uint64_t LONGEST_MS = 60'000;
    const std::uint64_t stops_at_ms = hosting.now_ms;
    while (!MatchAccess::rounds(round.ewa_match.value()).playing_out() && hosting.now_ms < stops_at_ms + LONGEST_MS) {
        round.frame_without_app(true);
    }

    REQUIRE(MatchAccess::rounds(round.ewa_match.value()).playing_out());
    REQUIRE_FALSE(round.bob_match);
    const auto said = round.read_toasts();
    REQUIRE(said.size() == 2);
    CHECK(said.at(0).heading == "Player left the round");
    CHECK(said.at(1).heading == "Your turn was left out");
    for (const RoundOfThree::Said& one : said) {
        CHECK(one.shown_ms + RoundOfThree::LOOK_EVERY_MS >= wh::app::Toast::SHOWN_MS);
        CHECK(one.shown_ms <= wh::app::Toast::SHOWN_MS + RoundOfThree::LOOK_EVERY_MS);
    }
}

TEST_CASE("a player back at a window minimised for too long is told that the turn ended early", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    RoundOfThree round;
    HostingApp& hosting = round.hosting;
    round.play_a_moment();
    if (!minimise_windows()) {
        SKIP("a video driver that can't minimise a window");
    }

    hosting.app.handle_events();
    // Longer than the others wait, and than a toast shows.
    constexpr std::uint64_t MINIMISED_MS = 20'000;
    for (const std::uint64_t until = hosting.now_ms + MINIMISED_MS; hosting.now_ms < until;) {
        round.frame_without_app(false);
        hosting.app.advance(hosting.now_ms);
    }

    // The others' play-out has begun.
    CHECK(MatchAccess::rounds(round.ewa_match.value()).online_round_phase() !=
          wh::protocol::session::RoundPhase::COMMITTING);
    restore_windows();
    const auto said = round.read_toasts();
    REQUIRE(said.size() == 1);
    CHECK(said.at(0).heading == "Your turn ended early");
    CHECK(said.at(0).shown_ms + RoundOfThree::LOOK_EVERY_MS >= wh::app::Toast::SHOWN_MS);
}

TEST_CASE("the host alone plays simultaneous turns against the bots added in the lobby, all of them in step", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Scheme "Short": turns of three seconds, played at once, and one round,
    // which ends the match also when nobody is left to win it.
    constexpr std::uint8_t NO_WINS_NEEDED = 0;
    constexpr std::uint8_t TURN_SECONDS = 3;
    constexpr auto ROUND_SECONDS = static_cast<std::uint8_t>(-8);
    const GameWithRecordings game;
    // Worms whose sprites move, so one that is hit comes to rest again.
    wh::testing::install_match_files(game.game, wh::testing::Sky::PAINTED, wh::testing::WindArrows::DRAWN,
                                     wh::testing::animated_worm_sprites());
    save_teams(game, {"1-UP", "2-UP"});
    install_image_landscapes(game);
    lobby::SchemeBody body = short_round_scheme();
    body.at(std::to_underlying(SchemeOption::TURN_TIME)) = TURN_SECONDS;
    body.at(std::to_underlying(SchemeOption::ROUND_TIME)) = ROUND_SECONDS;
    body.at(std::to_underlying(SchemeOption::NUMBER_OF_WINS)) = NO_WINS_NEEDED;
    wh::game::MatchScheme scheme(-1, true, body);
    scheme.set_wormhead_rules({.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS,
                               .turn_end = wh::assets::WormheadTurnEndPolicy::IMMEDIATE});
    REQUIRE(wh::game::save_user_scheme(game.game.folder().root(), "Short", scheme).has_value());

    // Host a game on the local network, by WORMHEAD rules: from HOST GAME, Up
    // to the rules, Right, and back down.
    HostingApp hosting{std::nullopt, game.settings()};
    const auto lit = [&] { return MenuScreen::focused(AppAccess::ui(hosting.app)); };
    hosting.light_the_game();
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_RIGHT, SDLK_RIGHT}, {SDL_SCANCODE_DOWN, SDLK_DOWN}});
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.run([&] { return hosting.page() == MenuPage::LOBBY; }));

    // The host's team: from the tab Down to the host's row, Right to Add your
    // team, and Enter; Down to 2-UP, and Enter.
    hosting.keys(
        {{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RIGHT, SDLK_RIGHT}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::ADD_TEAM);
    hosting.keys({{SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    REQUIRE(hosting.page() == MenuPage::LOBBY);
    // Right to the scheme, and Left twice, past Beginner, to "Short".
    hosting.keys({{SDL_SCANCODE_RIGHT, SDLK_RIGHT}});
    REQUIRE(lit() == "match-scheme");
    hosting.keys({{SDL_SCANCODE_LEFT, SDLK_LEFT}, {SDL_SCANCODE_LEFT, SDLK_LEFT}});
    // Up to the tab, and Down past the host's row to Add a bot: two of them.
    hosting.keys({{SDL_SCANCODE_UP, SDLK_UP}, {SDL_SCANCODE_DOWN, SDLK_DOWN}, {SDL_SCANCODE_DOWN, SDLK_DOWN}});
    REQUIRE(lit() == "lobby-add-bot");
    hosting.keys({{SDL_SCANCODE_RETURN, SDLK_RETURN}, {SDL_SCANCODE_RETURN, SDLK_RETURN}});
    CHECK(logged(hosting.logs, "the bot Bot1 joins the game Ola's game") == 1);
    CHECK(logged(hosting.logs, "the bot Bot2 joins the game Ola's game") == 1);
    // Their teams are in once Add your team is the fourth place.
    REQUIRE(hosting.run([&] { return AppAccess::ui(hosting.app).box("menu", "team-3").has_value(); }));
    hosting.keys({{SDL_SCANCODE_F6, SDLK_F6}});

    // START once everyone is ready.
    REQUIRE(hosting.run([&] {
        hosting.keys({{SDL_SCANCODE_F7, SDLK_F7}});
        return logged(hosting.logs, "the game Ola's game starts") == 1;
    }));

    // The match loads for half a second of the app's time, so nothing is drawn
    // meanwhile: a second's drawing or more on a slow machine. The bots'
    // matches are set up in the machine's time, so the app's goes slowly until
    // the first turns are in.
    const auto playing = [&]() -> const wh::app::MatchScreen* {
        return std::get_if<MatchScreen>(&AppAccess::screen(hosting.app));
    };
    const auto turn_played = [&] {
        return playing() != nullptr && MatchAccess::rounds(playing()->match()).round_number() > 0;
    };
    constexpr std::uint64_t MOST_MS_TO_A_TURN = 100'000;
    const std::uint64_t late = hosting.now_ms + MOST_MS_TO_A_TURN;
    wh::test::FramePace slow_pace(std::chrono::milliseconds(1));
    REQUIRE(hosting.play([&] {
        slow_pace.frame();
        return turn_played() || hosting.now_ms > late;
    }));
    REQUIRE(turn_played());

    // The host does nothing. No turn is lost on the way, nobody's match parts
    // from the others', and the match over shows the menu again.
    wh::test::FramePace pace;
    std::uint32_t rounds = 0;
    REQUIRE(hosting.play([&] {
        pace.frame();
        if (playing() == nullptr) {
            return true;
        }

        const auto& flow = MatchAccess::rounds(playing()->match());
        rounds = std::max(rounds, flow.round_number());
        REQUIRE(flow.last_round_faults().empty());
        REQUIRE(flow.parted_peers().empty());
        return false;
    }));
    CHECK(rounds > 1);
    CHECK(hosting.page() == MenuPage::LOBBY);
    CHECK_FALSE(AppAccess::toast(hosting.app).shown());
    CHECK(logged(hosting.logs, "a round of the game Ola's game is played") == 1);

    // Everyone back, START goes back to the lobby, where the bots still are.
    // Their matches end up to some seconds after the host's, at the same pace.
    REQUIRE(hosting.play([&] {
        pace.frame();
        press(SDL_SCANCODE_F7, SDLK_F7);
        return logged(hosting.logs, "the game Ola's game goes back to the lobby") == 1;
    }));
}

TEST_CASE("local Match setup launches Sequential Immediate and still refuses unimplemented WORMHEAD rules", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // A scheme file with Ghost worms on, a rule no match plays yet, so one
    // the WORMHEAD tab can't set.
    const GameWithRecordings game;
    save_teams(game, {"Robaki", "Krety"});
    wh::game::MatchScheme ghosts(wh::assets::test::made_builtin_schemes());
    ghosts.set_wormhead_rules({.ghost_worms = true});
    REQUIRE(wh::game::save_user_scheme(game.game.folder().root(), "Ghosts", ghosts).has_value());
    App app = hidden_app(game.settings());
    const wh::testing::CapturedLogs logs;
    to_match_setup(app);

    // Left from Intermediate: Beginner, then the file. PLAY refuses it.
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    key_on(app, SDL_SCANCODE_LEFT, SDLK_LEFT);
    REQUIRE(menu_of(app).choices().scheme.name() == "Ghosts");
    CHECK(menu_of(app).choices().scheme.wormhead_rules().ghost_worms);
    key_on(app, SDL_SCANCODE_F5, SDLK_F5);
    CHECK(std::holds_alternative<MenuScreen>(AppAccess::screen(app)));
    CHECK(AppAccess::toast(app).shown());
    CHECK(logged(logs, "the match doesn't start: this scheme's WORMHEAD rules are not playable in local matches.") ==
          1);

    // Open All rules -> WORMHEAD tab. A scheme that holds Ghost worms has its
    // row, under Turn mode and Turn end: put back to Off, the row goes and
    // Turn mode is lit. Then Turn end to Immediate (Sequential + Immediate).
    for (int row = 0; row < 8; ++row) {
        key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    }
    key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
    REQUIRE(menu_of(app).page() == MenuPage::SCHEME_RULES);
    key_on(app, SDL_SCANCODE_Q, SDLK_Q);
    CHECK(MenuScreen::focused(AppAccess::ui(app)) == "wormhead-turn-mode");
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    CHECK(MenuScreen::focused(AppAccess::ui(app)) == "wormhead-ghost-worms");
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    CHECK_FALSE(menu_of(app).choices().scheme.wormhead_rules().ghost_worms);
    CHECK(MenuScreen::focused(AppAccess::ui(app)) == "wormhead-turn-mode");
    key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    key_on(app, SDL_SCANCODE_RIGHT, SDLK_RIGHT);
    const wh::assets::WormheadRules wanted{.turn_mode = wh::assets::WormheadTurnMode::SEQUENTIAL,
                                           .turn_end = wh::assets::WormheadTurnEndPolicy::IMMEDIATE};
    CHECK(menu_of(app).choices().scheme.wormhead_rules() == wanted);
    key_on(app, SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    REQUIRE(menu_of(app).page() == MenuPage::MATCH_SETUP);

    // Add two teams and launch the Sequential + Immediate match.
    add_two_teams(app);
    key_on(app, SDL_SCANCODE_F5, SDLK_F5);
    AppAccess::finish_loading(app);
    REQUIRE(std::holds_alternative<MatchScreen>(AppAccess::screen(app)));
    CHECK_FALSE(std::get<MatchScreen>(AppAccess::screen(app)).match().simultaneous());
}
