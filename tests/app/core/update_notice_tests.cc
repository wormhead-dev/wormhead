// SPDX-License-Identifier: GPL-3.0-or-later
// The app and its release check: the notice the menu shows once GitHub's
// stand-in on this machine has answered, and Settings' Open button.
#include <app_access.hh>
#include <overlays/toast.hh>
#include <screens/menu_screen.hh>

#include <wh/app/app.hh>
#include <wh/app/version.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>
#include <wh/update/release_addresses.hh>

#include <support/captured_logs.hh>
#include <support/release_server.hh>
#include <support/shown_words.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::app::App;
using wh::app::MenuScreen;
using wh::app::test::AppAccess;
using wh::rmlui::test::shown_words;
using wh::sdl::gpu_available;
using wh::sdl::Visibility;
using wh::test::http_answer;
using wh::test::release_answer;
using wh::test::ReleaseServer;

namespace {

using OpenUrl = std::function<std::expected<void, std::string>(std::string_view)>;

// The app in a hidden window, asking `update_url` for the latest release.
App hidden_app(const std::string& update_url, OpenUrl&& open_url = {}) {
    auto app =
        App::create({.visibility = Visibility::HIDDEN, .update_url = update_url, .open_url = std::move(open_url)});
    if (!app) {
        FAIL(app.error());
    }

    return std::move(app).value();
}

// How many messages of the logs start with `start`.
std::size_t logged(const wh::testing::CapturedLogs& logs, std::string_view start) {
    return static_cast<std::size_t>(std::ranges::count_if(
        logs.logged(), [start](const wh::testing::Logged& entry) { return entry.text.starts_with(start); }));
}

// The app's frames go on while `server` answers, until the log has a
// message that starts with `start`.
bool frames_until_logged(App& app, ReleaseServer& server, const wh::testing::CapturedLogs& logs,
                         std::string_view start) {
    std::uint64_t now_ms = 0;
    return wh::test::until([&] {
        server.update();
        app.advance(now_ms += 1);
        return logged(logs, start) > 0;
    });
}

std::optional<std::string> notice(App& app) {
    REQUIRE(app.draw().has_value());
    return shown_words(AppAccess::ui(app), "menu", "update-notice");
}

// A key pressed and released on the app, which handles it and draws.
void key_on(App& app, SDL_Scancode scancode, SDL_Keycode keycode) {
    for (const bool down : {true, false}) {
        SDL_Event event{};
        event.type = static_cast<Uint32>(down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP);
        event.key.scancode = scancode;
        event.key.key = keycode;
        event.key.down = down;
        REQUIRE(SDL_PushEvent(&event));
    }

    app.handle_events();
    REQUIRE(app.draw().has_value());
}

}  // namespace

TEST_CASE("the menu says when GitHub has a release newer than this build", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    ReleaseServer server;
    server.answer(release_answer("v999.0.0"));
    const wh::testing::CapturedLogs logs;
    App app = hidden_app(server.url());
    CHECK_FALSE(notice(app));

    REQUIRE(frames_until_logged(app, server, logs, "a newer release 999.0.0 is available"));
    CHECK(notice(app) == "Update&nbsp;999.0.0 available");
}

TEST_CASE("the menu shows no notice when no release is newer, or when GitHub doesn't say", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    ReleaseServer server;
    const wh::testing::CapturedLogs logs;

    SECTION("the latest release is this build's") {
        server.answer(release_answer(std::format("v{}", wh::app::build_version().number)));
        App app = hidden_app(server.url());
        REQUIRE(frames_until_logged(app, server, logs, "no release is newer than this build"));
        CHECK_FALSE(notice(app));
    }

    SECTION("GitHub answers with an error") {
        server.answer(http_answer("404 Not Found", R"({"message":"Not Found"})"));
        App app = hidden_app(server.url());
        REQUIRE(frames_until_logged(app, server, logs, "the update check found nothing: GitHub answered 404"));
        CHECK_FALSE(notice(app));
    }

    CHECK(server.requests().size() == 1);
}

TEST_CASE("Settings' Open button opens the releases page, and a toast says when it doesn't open", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The test's browser: it takes the address, and opens it or not.
    std::vector<std::string> asked;
    std::expected<void, std::string> opens{};
    App app = hidden_app({}, [&](std::string_view url) {
        asked.emplace_back(url);
        return opens;
    });
    REQUIRE(app.draw().has_value());

    // Page Down twice is the Settings tab, which opens on General; Down
    // from there reaches the Updates row's Open.
    key_on(app, SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    key_on(app, SDL_SCANCODE_PAGEDOWN, SDLK_PAGEDOWN);
    constexpr int MOST_ROWS = 8;
    for (int row = 0; row < MOST_ROWS && MenuScreen::focused(AppAccess::ui(app)) != "open-releases"; ++row) {
        key_on(app, SDL_SCANCODE_DOWN, SDLK_DOWN);
    }
    REQUIRE(MenuScreen::focused(AppAccess::ui(app)) == "open-releases");
    const wh::testing::CapturedLogs logs;

    SECTION("the browser opens it") {
        key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
        CHECK(asked == std::vector<std::string>{std::string(wh::update::RELEASES_PAGE_URL)});
        CHECK_FALSE(AppAccess::toast(app).shown());
    }

    SECTION("there is no browser to open it") {
        opens = std::unexpected("no browser");
        key_on(app, SDL_SCANCODE_RETURN, SDLK_RETURN);
        CHECK(asked == std::vector<std::string>{std::string(wh::update::RELEASES_PAGE_URL)});
        CHECK(AppAccess::toast(app).shown());
        CHECK(shown_words(AppAccess::ui(app), "toast", "toast-heading") == "The releases page doesn't open");
        CHECK(logged(logs, "the releases page doesn't open: no browser") == 1);
    }
}
