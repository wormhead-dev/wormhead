// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/host_place.hh>
#include <online/join_games.hh>
#include <pages/add_team_page.hh>
#include <pages/join_game_page.hh>
#include <pages/map_editor_page.hh>
#include <pages/match_setup_page.hh>
#include <pages/replays_page.hh>
#include <pages/scheme_rules_page.hh>
#include <pages/scheme_weapons_page.hh>
#include <pages/sections_page.hh>
#include <pages/settings_page.hh>
#include <pages/team_editor_page.hh>
#include <pages/update_line.hh>
#include <pages/version_line.hh>
#include <screens/menu_screen.hh>
#include <screens/screen_request.hh>

#include <wh/app/settings.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/menu/menu_page.hh>
#include <wh/protocol/wormnet/browse.hh>
#include <wh/rmlui/shown_text.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>
#include <wh/ui/input.hh>
#include <wh/ui/sound.hh>
#include <wh/wormnet/game_list.hh>

#include <support/captured_logs.hh>
#include <support/fake_lan_host.hh>
#include <support/fake_wormnet.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::app::HostPlace;
using wh::app::JoinGames;
using wh::app::MenuScreen;
using wh::app::ScreenRequest;
using wh::menu::MenuPage;
using wh::rmlui::UI;
using wh::test::FakeLanHost;
using wh::test::FakeWormnet;
using wh::ui::Key;
using wh::ui::KeyChanged;
using wh::ui::Sound;
using wh::wormnet::ListedGame;

namespace {

constexpr int WIDE = 1280;
constexpr int TALL = 720;
constexpr std::int64_t LOCAL_QUERY_INTERVAL = 2000;

// Two games of one channel: "Pass me" is the newer, by its id.
constexpr std::string_view OPEN_GAMES =
    "HTTP/1.1 200 OK\r\n\r\n"
    "<GAMELISTSTART>\r\n"
    "<GAME Normal\xA0game Olek 10.0.0.7:17015 49 1 0 3401 1686588496><BR>\r\n"
    "<GAME Pass\xA0me J\xF3zek 10.0.0.8 37 1 1 3407 0><BR>\r\n"
    "<GAMELISTEND>\r\n";
constexpr std::string_view NEWER_GAME_ALONE =
    "HTTP/1.1 200 OK\r\n\r\n"
    "<GAMELISTSTART>\r\n"
    "<GAME Pass\xA0me J\xF3zek 10.0.0.8 37 1 1 3407 0><BR>\r\n"
    "<GAMELISTEND>\r\n";
constexpr std::string_view BROKEN_PAGE = "HTTP/1.1 500 Internal Server Error\r\n\r\n";
constexpr std::string_view ROPE_GAMES =
    "HTTP/1.1 200 OK\r\n\r\n"
    "<GAMELISTSTART>\r\n"
    "<GAME Rope\xA0race Skipper 1.2.3.4 37 1 0 3405 1686588496><BR>\r\n"
    "<GAMELISTEND>\r\n";

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

// The menu in a hidden window, after the models the app makes for its
// pages; a WormNET and a host on the local network, both on this machine,
// for the page's games; and the app's frames.
struct JoinPage {
    JoinPage()
        : window(must(wh::sdl::create_window("wh-app-core-tests", WIDE, TALL, wh::sdl::WindowState::NORMAL,
                                             wh::sdl::WindowMode::WINDOWED)))
        , device(must(wh::sdl::create_gpu_device()))
        , swapchain(must(wh::sdl::create_swapchain(device, window)))
        , ui(must(UI::create(device, swapchain)))
        , screen(menu()) {
        // The local network is silent until a test lets its host answer.
        host.answering = false;
    }

    [[nodiscard]] wh::wormnet::GameListOptions wormnet_options() const {
        return {.host = "127.0.0.1", .port = wormnet.port(), .name = "Skipper", .local_query = host.at()};
    }

    void open() {
        CHECK(screen.apply_action("game:join", ui) == ScreenRequest::NONE);
        REQUIRE(screen.page() == MenuPage::JOIN_GAME);
        ui.update({.width = WIDE, .height = TALL});
    }

    // A frame of the servers and of the app at `now`: the games follow the
    // page, the page is laid out, and the row lit is told.
    void frame(JoinGames& games) {
        wormnet.update();
        host.update();
        games.follow(ui, screen.page() == MenuPage::JOIN_GAME, static_cast<std::uint64_t>(now));
        ui.update({.width = WIDE, .height = TALL});
        for (const wh::rmlui::ShownText& shown : ui.take_shown()) {
            if (shown.model == wh::app::JOIN_GAME_MODEL && shown.name == "lit") {
                games.light(shown.text);
            }
        }
    }

    // Frames until `done`. Whether it came.
    [[nodiscard]] bool run(JoinGames& games, const std::function<bool()>& done) {
        return wh::test::until([&] {
            frame(games);
            return done();
        });
    }

    // Frames until the focus is on the element `id` names.
    [[nodiscard]] bool lights(JoinGames& games, std::string_view id) {
        return run(games, [&] { return MenuScreen::focused(ui) == id; });
    }

    // Frames until `count` reads of WormNET's games came to their end, which
    // the log tells of.
    [[nodiscard]] bool read(JoinGames& games, std::size_t count) {
        return run(games, [&] { return reads() >= count; });
    }

    [[nodiscard]] std::size_t reads() const {
        return static_cast<std::size_t>(std::ranges::count_if(logs.logged(), [](const wh::testing::Logged& entry) {
            return entry.text.starts_with("the games to join were read");
        }));
    }

    void press(Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
    }

    wh::testing::CapturedLogs logs;
    wh::sdl::Video video;
    wh::sdl::Window window;
    wh::sdl::GpuDevice device;
    wh::sdl::Swapchain swapchain;
    UI ui;
    MenuScreen screen;
    FakeWormnet wormnet;
    FakeLanHost host{{.name = "Garden", .host = "Ola", .password = false, .joinable = true}};
    std::int64_t now = 0;

private:
    MenuScreen menu() {
        const std::filesystem::path base = must(wh::sdl::base_folder());
        for (const char* file : {"Nunito-Bold.ttf", "LilitaOne-Regular.ttf", "JetBrainsMono-Bold.ttf"}) {
            must(ui.load_font(base / "fonts" / file));
        }

        must(wh::app::add_settings_model(ui, wh::app::Settings{}));
        must(wh::app::add_replays_model(ui));
        must(wh::app::add_sections_model(ui));
        must(wh::app::add_version_model(ui));
        must(wh::app::add_update_model(ui));
        must(wh::app::add_match_setup_model(ui, wh::game::MatchScheme{}));
        must(wh::app::add_saved_teams_model(ui));
        must(wh::app::add_map_editor_model(ui));
        must(wh::app::add_team_editor_model(ui));
        must(wh::app::add_scheme_weapons_model(ui));
        must(wh::app::add_scheme_rules_model(ui));
        must(wh::app::add_join_game_model(ui));
        MenuScreen shown = must(MenuScreen::create(ui, {.folder = base}));
        ui.update({.width = WIDE, .height = TALL});
        return shown;
    }
};

}  // namespace

TEST_CASE("the WormNET page asks nobody before it shows, then lists the games read with the first one lit", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinPage page;
    page.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    page.wormnet.game_lists["RopersHeaven"] = ROPE_GAMES;
    page.host.answering = true;
    JoinGames games(page.wormnet_options());

    // On the Game page the frames go by, and a minute.
    for (int frame = 0; frame < 20; ++frame) {
        page.frame(games);
        page.now += wh::protocol::wormnet::GAME_LIST_INTERVAL;
    }
    CHECK(page.wormnet.logins == 0);
    CHECK(page.wormnet.chat_connections == 0);
    CHECK(page.host.queries == 0);

    // The page opens on its tab, and the first game takes the focus as the
    // games come, under its head: the local network's, or WormNET's newest.
    page.open();
    CHECK(MenuScreen::focused(page.ui) == "tab-game");
    REQUIRE(page.lights(games, "join-row-1"));
    REQUIRE(page.read(games, 1));
    REQUIRE(page.run(games, [&] { return page.host.queries > 0; }));
    CHECK(page.wormnet.logins == 1);

    // Four games under three heads: Down goes through them and stops at
    // JOIN GAME under them.
    REQUIRE(page.run(
        games, [&] { return MenuScreen::focus(page.ui, "join-row-6") && MenuScreen::focus(page.ui, "join-row-0"); }));
    CHECK_FALSE(MenuScreen::focus(page.ui, "join-row-7"));
    for (const char* row : {"join-row-1", "join-row-2", "join-row-3", "join-row-4", "join-row-5", "join-row-6"}) {
        page.press(Key::DOWN);
        CHECK(MenuScreen::focused(page.ui) == row);
    }

    // The last game, on WormNET with no password, asks to be joined as it
    // is pressed.
    std::ignore = page.ui.take_sounds();
    page.press(Key::RETURN);
    CHECK(page.ui.take_sounds() == std::vector<Sound>{Sound::CLICK});
    CHECK(page.ui.take_actions() == std::vector<std::string>{"join:game:6"});
    CHECK(page.logs.warnings().empty());
}

TEST_CASE("a head names where a game is hosted, its room or the local network, and a game's row names none", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinPage page;
    page.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    page.wormnet.game_lists["RopersHeaven"] = ROPE_GAMES;
    page.host.answering = true;
    JoinGames games(page.wormnet_options());
    page.open();
    REQUIRE(page.run(games, [&] { return MenuScreen::focus(page.ui, "join-row-6"); }));

    // The local network's head and game, then each room's head and games.
    const HostPlace local;
    const HostPlace anything_goes{.room = "#AnythingGoes"};
    const HostPlace ropers_heaven{.room = "#RopersHeaven"};
    const std::vector<std::optional<HostPlace>> places{local,        std::nullopt,  anything_goes, std::nullopt,
                                                       std::nullopt, ropers_heaven, std::nullopt,  std::nullopt};
    for (std::size_t row = 0; row < places.size(); ++row) {
        CAPTURE(row);
        CHECK(games.host_place(row) == places[row]);
    }
}

TEST_CASE(
    "the games the app joins are every game listed, the local network's and WormNET's, a password's too, "
    "as the page listed them",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinPage page;
    page.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    page.wormnet.game_lists["RopersHeaven"] = ROPE_GAMES;
    page.host.answering = true;
    JoinGames games(page.wormnet_options());
    page.open();
    REQUIRE(page.run(games, [&] { return MenuScreen::focus(page.ui, "join-row-6"); }));

    // Every game, but no head; past the rows, nothing.
    const std::vector<std::optional<std::string>> names{std::nullopt,  "Garden",     std::nullopt, "Pass me",
                                                        "Normal game", std::nullopt, "Rope race",  std::nullopt};
    for (std::size_t row = 0; row < names.size(); ++row) {
        CAPTURE(row);
        const std::optional<ListedGame> game = games.game_at(row);
        CHECK(game.transform([](const ListedGame& listed) { return listed.name; }) == names[row]);
    }

    // Where the game is, and its id, as WormNET lists them.
    const ListedGame rope = games.game_at(6).value_or(ListedGame{});
    CHECK(rope.name == "Rope race");
    CHECK(rope.address == "1.2.3.4");
    CHECK(rope.id == 3405);
    CHECK(rope.channel == "#RopersHeaven");

    // The local network's game is where its answer came from, at the port
    // it names.
    const ListedGame garden = games.game_at(1).value_or(ListedGame{});
    CHECK(garden.local_network);
    CHECK(garden.address == "127.0.0.1");
    CHECK(garden.port == page.host.game.port);
}

TEST_CASE("the focus stays with the lit row as the list changes around it", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinPage page;
    page.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    JoinGames games(page.wormnet_options());
    page.open();

    // Under the local network's head, with no game, #AnythingGoes's two
    // games, the newer first, over #RopersHeaven with none; the older one is
    // lit.
    REQUIRE(page.lights(games, "join-row-2"));
    page.press(Key::DOWN);
    REQUIRE(page.lights(games, "join-row-3"));

    // A game found on the local network goes over them, under its head: the
    // lit game is a row lower, and the focus with it, with no sound of its
    // own: nobody moved it.
    std::ignore = page.ui.take_sounds();
    page.host.answering = true;
    page.now += LOCAL_QUERY_INTERVAL;
    REQUIRE(page.lights(games, "join-row-4"));
    CHECK(page.ui.take_sounds().empty());

    // Read again, WormNET has the lit game no more: the focus is on the row
    // in its place, #RopersHeaven's head, the last row there is now.
    page.wormnet.game_lists["AnythingGoes"] = NEWER_GAME_ALONE;
    games.read_again();
    REQUIRE(page.read(games, 2));
    REQUIRE(page.lights(games, "join-row-4"));
    CHECK_FALSE(MenuScreen::focus(page.ui, "join-row-5"));

    // The row under the focus is the lit one from then on: with the local
    // network's game gone from over it, the focus goes up with it.
    page.host.answering = false;
    REQUIRE(page.run(games, [&] {
        page.now += LOCAL_QUERY_INTERVAL;
        return MenuScreen::focused(page.ui) == "join-row-3";
    }));

    // With every room gone, as no room's games could be read, the focus is
    // on the row left, the local network's head, and the games that come
    // later don't take it from there.
    page.wormnet.game_lists["AnythingGoes"] = BROKEN_PAGE;
    page.wormnet.game_lists["RopersHeaven"] = BROKEN_PAGE;
    games.read_again();
    REQUIRE(page.lights(games, "join-row-0"));
    page.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    page.wormnet.game_lists.erase("RopersHeaven");
    games.read_again();
    REQUIRE(page.read(games, 4));
    for (int frame = 0; frame < 5; ++frame) {
        page.frame(games);
    }
    CHECK(MenuScreen::focused(page.ui) == "join-row-0");
    // Down from it is the first room's head.
    page.press(Key::DOWN);
    CHECK(MenuScreen::focused(page.ui) == "join-row-1");
}

TEST_CASE("games that come while the focus is elsewhere don't take it", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinPage page;
    page.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    JoinGames games(page.wormnet_options());
    page.open();
    page.frame(games);
    REQUIRE(MenuScreen::focus(page.ui, "tab-replays"));

    REQUIRE(page.read(games, 1));
    for (int frame = 0; frame < 5; ++frame) {
        page.frame(games);
    }
    CHECK(MenuScreen::focused(page.ui) == "tab-replays");
    // The rows are there under the tabs, the local network's head first.
    page.press(Key::DOWN);
    CHECK(MenuScreen::focused(page.ui) == "join-row-0");
}

TEST_CASE("the games are read again when asked and every minute while the page shows, and not while it is away",
          "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinPage page;
    page.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    JoinGames games(page.wormnet_options());
    page.open();
    REQUIRE(page.read(games, 1));

    // Each read asks for the games of both channels.
    constexpr int CHANNELS = 2;
    CHECK(page.wormnet.game_lists_asked == CHANNELS);

    // The second of the two games is lit.
    REQUIRE(page.lights(games, "join-row-2"));
    page.press(Key::DOWN);
    REQUIRE(page.lights(games, "join-row-3"));

    // Asked for.
    games.read_again();
    REQUIRE(page.read(games, 2));
    CHECK(page.wormnet.game_lists_asked == 2 * CHANNELS);

    // A minute after the last read.
    page.now += wh::protocol::wormnet::GAME_LIST_INTERVAL;
    REQUIRE(page.read(games, 3));
    CHECK(page.wormnet.game_lists_asked == 3 * CHANNELS);

    // A read that runs as the page goes is carried to its end.
    games.read_again();
    REQUIRE(page.run(games, [&] { return page.wormnet.game_lists_asked > 3 * CHANNELS; }));
    CHECK(page.screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, page.ui));
    REQUIRE(page.screen.page() == MenuPage::GAME);
    REQUIRE(page.read(games, 4));
    CHECK(page.wormnet.game_lists_asked == 4 * CHANNELS);

    // Away from the page nothing is asked: not a minute later, and not when
    // a read was asked for as the page went.
    const int queries = page.host.queries;
    games.read_again();
    for (int frame = 0; frame < 20; ++frame) {
        page.now += wh::protocol::wormnet::GAME_LIST_INTERVAL;
        page.frame(games);
    }
    CHECK(page.wormnet.game_lists_asked == 4 * CHANNELS);
    CHECK(page.host.queries == queries);

    // Back on the page, which opens on its tab, the games are read at once,
    // as their minute is long over, and the game lit last is lit again.
    page.open();
    CHECK(MenuScreen::focused(page.ui) == "tab-game");
    REQUIRE(page.read(games, 5));
    REQUIRE(page.lights(games, "join-row-3"));
    // The server was logged in to once.
    CHECK(page.wormnet.logins == 1);
}

TEST_CASE("a new name is asked with from the page's next showing, and the same name or nick changes nothing", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    JoinPage page;
    page.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    JoinGames games(page.wormnet_options());
    page.open();
    REQUIRE(page.read(games, 1));
    REQUIRE(page.lights(games, "join-row-2"));
    CHECK(std::ranges::contains(page.wormnet.chat_lines, "NICK Skipper"));

    // The name is changed on the Settings tab, away from the page.
    const auto away = [&] {
        CHECK(page.screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, page.ui));
        REQUIRE(page.screen.page() == MenuPage::GAME);
        page.frame(games);
    };
    away();
    games.set_name("Skipper");
    page.open();
    REQUIRE(page.lights(games, "join-row-2"));
    CHECK(page.wormnet.logins == 1);

    // Nor does a name WormNET knows by the same nick.
    away();
    games.set_name("Skipper \xC5\x81");
    page.open();
    REQUIRE(page.lights(games, "join-row-2"));
    CHECK(page.wormnet.logins == 1);

    away();
    games.set_name("Ola");
    page.open();
    REQUIRE(page.read(games, 2));
    CHECK(std::ranges::contains(page.wormnet.chat_lines, "NICK Ola"));
    CHECK(page.wormnet.logins == 2);
    REQUIRE(page.lights(games, "join-row-2"));
}
