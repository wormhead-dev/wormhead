// SPDX-License-Identifier: GPL-3.0-or-later
// wh::app::App -- the program as main.cc runs it: made from the run's
// options, then its events, time and frames, until it stops. What it holds
// (RunningApp) is wh-app-core's own.
#pragma once

#include <wh/app/hosting_options.hh>
#include <wh/app/settings.hh>
#include <wh/game/match/match.hh>
#include <wh/sdl/window/window.hh>
#include <wh/wormnet/game_list.hh>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

class RunningApp;

namespace test {
struct AppAccess;
}  // namespace test

inline constexpr const char* WINDOW_TITLE = "WORMHEAD";

// A run with no folder of the game's set yet, which opens on the Welcome
// page with the folder `found` in Steam, when there is one.
struct FirstRun {
    std::optional<std::filesystem::path> found;
};

// What the app opens on.
struct AppOptions {
    Settings settings{};
    // The run's game folder: --game-dir's, or else the settings' own.
    std::filesystem::path game_folder{};
    sdl::Visibility visibility = sdl::Visibility::SHOWN;
    // A match whose screen opens in place of the menu.
    std::optional<game::Match> match{};
    // A first run opens on the Welcome page.
    std::optional<FirstRun> first_run{};
    // Where the WormNET page reads its games: WormNET's server and
    // where the local network is asked, both named by the run. Left as it
    // is, neither is asked. Its name is the settings' player's.
    wormnet::GameListOptions wormnet{};
    // Where a game the player hosts in a WormNET room opens: WormNET's
    // server, the WormNAT2 proxy and the lookup of this machine's own
    // addresses for a game hosted directly, all named by the run, and where
    // its players connect. Left as it is, nobody is reached.
    HostingOptions hosting{};
    // Where the release check reads GitHub's latest release as the app
    // starts. Left as it is, no check is made.
    std::string update_url{};
    // Opens an address in the player's browser, as Settings' Open does with
    // the releases page; why not, when it doesn't open. Left as it is, the
    // system opens it. A test takes the address instead.
    std::function<std::expected<void, std::string>(std::string_view)> open_url{};
};

class App {
public:
    // On the menu, or on the options' match's screen when there is one; on
    // a first run, on the Welcome page.
    [[nodiscard]] static std::expected<App, std::string> create(AppOptions&& options);

    App(App&& other) noexcept;
    App& operator=(App&& other) noexcept;
    ~App();

    // False once a quit or a window close request is handled, or once the
    // app has nothing to show, and the game the player hosted is off
    // WormNET's list: a game hosted closes as the app stops, and the app's
    // frames go on until WormNET was told, as a game joined is left and
    // its host told.
    [[nodiscard]] bool running() const;

    // Why the app stopped, when it stopped for want of something to show.
    [[nodiscard]] const std::optional<std::string>& failure() const;

    void handle_events();
    // The screen's time: a match's engine frames due by `now_ms`, the app's
    // milliseconds; a toast's; the WormNET page's reads of its games; and
    // the game the player hosts.
    void advance(std::uint64_t now_ms);
    [[nodiscard]] std::expected<void, std::string> draw();
    // When the frame after the one drawn by `now_ns`, the app's nanoseconds,
    // is to start: none while frames wait for the screen's refresh. With
    // V-sync off the menu's frames and a match's come at the screen's refresh
    // rate, as it shows no more, and so do a stopped app's, which draws none.
    [[nodiscard]] std::optional<std::uint64_t> next_frame_ns(std::uint64_t now_ns);

    // Kept up with the window's size and state, to save for the next run.
    [[nodiscard]] const Settings& settings() const;

    // Whether a page changed the settings since the last call, so they're
    // saved then and not only at exit. A slider's moves and a name's keys
    // count once they have stood still for SAVE_DELAY_MS: a drag, a key held
    // down or a name typed changes them many times a second, and the file is
    // written once for them.
    [[nodiscard]] bool take_settings_changed();
    static constexpr std::uint64_t SAVE_DELAY_MS = 1000;

private:
    // The tests' way to what the app shows, which main.cc has no need of.
    friend struct test::AppAccess;

    explicit App(std::unique_ptr<RunningApp>&& running);

    // On the heap: what it holds is large, and a moved App keeps it where
    // it is.
    std::unique_ptr<RunningApp> running_;
};

}  // namespace wh::app
