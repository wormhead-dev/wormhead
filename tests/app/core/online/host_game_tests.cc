// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/game_schemes.hh>
#include <online/host_game.hh>
#include <online/joined_game.hh>
#include <overlays/toast.hh>
#include <pages/add_team_page.hh>
#include <pages/host_game_page.hh>
#include <pages/join_game_page.hh>
#include <pages/lobby_page.hh>
#include <pages/map_editor_page.hh>
#include <pages/match_setup_page.hh>
#include <pages/replays_page.hh>
#include <pages/scheme_rules_page.hh>
#include <pages/scheme_weapons_page.hh>
#include <pages/sections_page.hh>
#include <pages/settings_page.hh>
#include <pages/team_editor_page.hh>
#include <pages/version_line.hh>
#include <screens/menu_screen.hh>
#include <screens/screen_request.hh>

#include <wh/app/settings.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/map.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/match.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/menu/menu_action.hh>
#include <wh/menu/menu_page.hh>
#include <wh/network/endpoint.hh>
#include <wh/network/udp_socket.hh>
#include <wh/protocol/lan/discovery.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/rmlui/page_box.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>
#include <wh/ui/input.hh>
#include <wh/ui/sound.hh>
#include <wh/wormnet/game_list.hh>
#include <wh/wormnet/listed_game.hh>

#include <support/builtin_schemes_folder.hh>
#include <support/builtin_schemes_program.hh>
#include <support/captured_logs.hh>
#include <support/fake_wormnat.hh>
#include <support/fake_wormnet.hh>
#include <support/installed_schemes.hh>
#include <support/lobby_player.hh>
#include <support/looked_up.hh>
#include <support/loopback_ports.hh>
#include <support/synthetic_match.hh>
#include <support/temp_folder.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

using wh::app::HostGame;
using wh::app::Toast;
using wh::network::UdpSocket;
using wh::rmlui::UI;
using wh::test::FakeWormnat;
using wh::test::FakeWormnet;
using wh::test::LobbyPlayer;

namespace {

// The host's own map as data\current.thm of a generated map.
wh::game::MapFile own_file(const wh::assets::MapHeader& map) {
    return wh::game::MapFile{.thm = wh::assets::write_generated_thm(map)};
}

// A colour map's data\current.thm, its picture noise so that its PNG runs
// past one 5120-byte piece.
wh::game::MapFile picture_file(const wh::assets::MapHeader& map) {
    wh::assets::MapPicture picture;
    picture.header = map;
    picture.width = 640;
    picture.height = 32;
    picture.palette_count = 6;
    for (std::uint8_t entry = 1; entry < 6; ++entry) {
        picture.palette.at(entry) = wh::assets::Rgb{.red = entry, .green = 40, .blue = 80};
    }
    picture.pixels.resize(std::size_t{picture.width} * picture.height);
    std::uint32_t noise = 1;
    for (std::uint8_t& pixel : picture.pixels) {
        noise = (noise * 1'103'515'245U) + 12'345U;
        pixel = static_cast<std::uint8_t>((noise >> 16U) % 6U);
    }
    return wh::game::MapFile{.thm = wh::assets::write_png_thm(picture).value()};
}

namespace lan = wh::protocol::lan;
namespace lobby = wh::protocol::lobby;

constexpr int WIDE = 1280;
constexpr int TALL = 720;
// The game's id in the fake server's answer to a Create.
constexpr std::string_view GAME_ID = "3410";
const wh::app::HostPlace IN_ROOM{.room = "#AnythingGoes"};
const wh::app::HostPlace ON_LOCAL_NETWORK;
// The WormNAT2 switch as the settings have it by default.
constexpr bool THROUGH_WORMNAT2 = true;
// An address of documentation's (RFC 5737), where a game hosted directly is
// listed.
constexpr std::string_view LISTED_AT = "192.0.2.7";
// A frame of the test's clock.
constexpr std::uint64_t FRAME_MS = 10;
// A START's random bits where the seed doesn't matter.
constexpr std::uint32_t ANY_RANDOM = 1;
// An image landscape's ImgHoles table as long as WA.exe reads, every draw
// with spawn points enough, so the table picks a seed of its own.
constexpr std::size_t IMGHOLES_TABLE_SIZE = 1840;
constexpr char IMGHOLES_SPAWN_POINTS = 18;

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

UdpSocket announced_at() {
    auto socket = UdpSocket::open({.address = wh::network::LOOPBACK});
    REQUIRE(socket.has_value());
    return std::move(socket).value();
}

// The models of the pages a hosted game shows, in a hidden window; a
// WormNET and a proxy on this machine for the game, the players the test
// plays, and the app's frames.
struct Hosting {
    Hosting()
        : window(must(wh::sdl::create_window("wh-app-core-tests", WIDE, TALL, wh::sdl::WindowState::NORMAL,
                                             wh::sdl::WindowMode::WINDOWED)))
        , device(must(wh::sdl::create_gpu_device()))
        , swapchain(must(wh::sdl::create_swapchain(device, window)))
        , ui(must(UI::create(device, swapchain))) {
        must(wh::app::add_host_game_model(ui));
        must(wh::app::add_lobby_model(ui));
    }

    [[nodiscard]] wh::app::HostingOptions options(std::uint16_t proxy_port) const {
        return {.server = "127.0.0.1",
                .server_port = wormnet.port(),
                .proxy = "127.0.0.1",
                .proxy_port = proxy_port,
                .own_addresses = own_addresses,
                .local_answer_at = {.address = wh::network::LOOPBACK},
                .local_announce_at = std::nullopt,
                .game_at = {.address = wh::network::LOOPBACK, .port = wh::test::free_port()},
                .country = {}};
    }

    [[nodiscard]] wh::app::HostingOptions options() const { return options(proxy.port()); }

    // The local network on this machine: the game answers its queries at
    // `answer_port` and announces itself to `announced`.
    [[nodiscard]] wh::app::HostingOptions local_options() const {
        wh::app::HostingOptions local = options();
        local.local_answer_at = {.address = wh::network::LOOPBACK, .port = answer_port};
        local.local_announce_at = announced.local_endpoint();
        return local;
    }

    // A player on the local network, who joins at the game's own port.
    LobbyPlayer& join_locally(std::string_view nick, std::uint16_t port, std::optional<std::string> password) {
        players.push_back(std::make_unique<LobbyPlayer>(nick, lan::GAME_ID, port, schemes, std::move(password)));
        return *players.back();
    }

    // The next record the game announces, once it came.
    [[nodiscard]] lan::Game next_announced() {
        std::optional<wh::network::Datagram> datagram;
        REQUIRE(wh::test::until([&] {
            datagram = announced.receive();
            return datagram.has_value();
        }));
        const auto record = lan::read_game(datagram.value().bytes);
        REQUIRE(record.has_value());
        return record.value();
    }

    LobbyPlayer& join(std::string_view nick, std::optional<std::string> password = std::nullopt) {
        return join_at(nick, proxy.game_port(), std::move(password));
    }

    // A player on WormNET who joins at `port`: the proxy's for the game, or
    // the game's own for one hosted directly.
    LobbyPlayer& join_at(std::string_view nick, std::uint16_t port,
                         std::optional<std::string> password = std::nullopt) {
        players.push_back(std::make_unique<LobbyPlayer>(nick, GAME_ID, port, schemes, std::move(password)));
        return *players.back();
    }

    // A key pressed and let go; where the focus is then.
    [[nodiscard]] std::string pressed(wh::ui::Key key) {
        CHECK(ui.apply(wh::ui::KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(wh::ui::KeyChanged{.key = key, .down = false}));
        ui.update({.width = WIDE, .height = TALL});
        return wh::app::MenuScreen::focused(ui);
    }

    // The menu over the models, with the pages' fonts and the models of the
    // menu's other pages, on Host a game as the WormNET page opens it.
    [[nodiscard]] wh::app::MenuScreen host_game_page() {
        const std::filesystem::path base = must(wh::sdl::base_folder());
        for (const char* file : {"Nunito-Bold.ttf", "LilitaOne-Regular.ttf", "JetBrainsMono-Bold.ttf"}) {
            must(ui.load_font(base / "fonts" / file));
        }

        must(wh::app::add_settings_model(ui, wh::app::Settings{}));
        must(wh::app::add_replays_model(ui));
        must(wh::app::add_sections_model(ui));
        must(wh::app::add_version_model(ui));
        must(wh::app::add_match_setup_model(ui, wh::game::MatchScheme{}));
        must(wh::app::add_saved_teams_model(ui));
        must(wh::app::add_map_editor_model(ui));
        must(wh::app::add_team_editor_model(ui));
        must(wh::app::add_scheme_weapons_model(ui));
        must(wh::app::add_scheme_rules_model(ui));
        must(wh::app::add_join_game_model(ui));
        wh::app::MenuScreen menu = must(wh::app::MenuScreen::create(ui, {.folder = base}));
        std::ignore = menu.apply_action("game:join", ui);
        std::ignore = menu.apply_action(wh::menu::OPEN_HOST_GAME, ui);
        REQUIRE(menu.page() == wh::menu::MenuPage::HOST_GAME);
        ui.update({.width = WIDE, .height = TALL});
        return menu;
    }

    // The menu on the lobby, as HOST GAME opens it.
    [[nodiscard]] wh::app::MenuScreen lobby_page() {
        wh::app::MenuScreen menu = host_game_page();
        std::ignore = menu.apply_action(wh::menu::OPEN_LOBBY, ui);
        REQUIRE(menu.page() == wh::menu::MenuPage::LOBBY);
        ui.update({.width = WIDE, .height = TALL});
        return menu;
    }

    // Whether the menu shows the element `id` names.
    [[nodiscard]] bool shows(std::string_view id) const { return ui.box("menu", id).has_value(); }

    // A frame of everyone; what the game's toast says, if it says something.
    std::optional<Toast::Words> frame(HostGame& game, bool kept = true) {
        wormnet.update();
        proxy.update();
        std::optional<Toast::Words> said = game.follow(ui, kept, now_ms);
        for (const std::unique_ptr<LobbyPlayer>& player : players) {
            player->update(static_cast<std::int64_t>(now_ms));
        }
        now_ms += FRAME_MS;
        return said;
    }

    // Frames until `done`. Whether it came.
    [[nodiscard]] bool run(HostGame& game, const std::function<bool()>& done, bool kept = true) {
        return wh::test::until([&] {
            std::ignore = frame(game, kept);
            return done();
        });
    }

    // Some frames, whatever they bring.
    void run_on(HostGame& game) {
        constexpr int FRAMES = 50;
        for (int frame = 0; frame < FRAMES; ++frame) {
            std::ignore = this->frame(game);
        }
    }

    // Frames until the game was listed, and `player`'s join ended, in the
    // lobby or not.
    [[nodiscard]] bool settle(HostGame& game, const LobbyPlayer& player) {
        return run(game, [&] {
            return player.client().step() == lobby::Step::LOBBY || player.client().step() == lobby::Step::ENDED;
        });
    }

    [[nodiscard]] bool listed() const { return !asked("Cmd=Create").empty(); }

    // The first of WormNET's game requests that starts with `start`, or
    // nothing.
    [[nodiscard]] std::string asked(std::string_view start) const {
        const auto found = std::ranges::find_if(wormnet.game_asked,
                                                [&](const std::string& asked) { return asked.starts_with(start); });
        return found == wormnet.game_asked.end() ? std::string() : *found;
    }

    const wh::testing::CapturedLogs logs;
    wh::sdl::Video video;
    wh::sdl::Window window;
    wh::sdl::GpuDevice device;
    wh::sdl::Swapchain swapchain;
    UI ui;
    FakeWormnet wormnet;
    FakeWormnat proxy;
    // This machine's addresses as the run looks them up: the one a game
    // hosted directly is listed at.
    wh::network::NameLookup own_addresses = wh::test::looked_up(LISTED_AT);
    std::uint16_t answer_port = wh::test::free_udp_port();
    UdpSocket announced = announced_at();
    const wh::assets::BuiltinSchemes builtins = wh::assets::test::made_builtin_schemes();
    wh::app::GameSchemes schemes{builtins};
    std::vector<std::unique_ptr<LobbyPlayer>> players;
    std::uint64_t now_ms = 0;
};

// A team of a player's store, by its name alone.
lobby::StoredTeam stored_team(std::string_view name) {
    lobby::StoredTeam team{};
    team[lobby::stored::IN_USE] = 1;
    std::ranges::transform(name, team.begin() + lobby::stored::NAME,
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
    return team;
}

// How many times `text` was logged.
std::size_t logged(const wh::testing::CapturedLogs& logs, std::string_view text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(logs.logged(), [text](const wh::testing::Logged& entry) { return entry.text == text; }));
}

std::size_t logged(const wh::testing::CapturedLogs& logs, spdlog::level::level_enum level, std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(
        logs.logged(),
        [level, text](const wh::testing::Logged& entry) { return entry.level == level && entry.text == text; }));
}

}  // namespace

TEST_CASE("a game hosted in a room is listed there by the player's name, and its lobby starts as WA.exe's host does",
          "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    HostGame game(hosting.options(), THROUGH_WORMNAT2);
    // Nothing opens before HOST GAME.
    REQUIRE_FALSE(hosting.frame(game).has_value());
    game.choose_place(IN_ROOM, "Ola", hosting.ui);
    for (int frame = 0; frame < 10; ++frame) {
        REQUIRE_FALSE(hosting.frame(game, false).has_value());
    }
    CHECK(hosting.wormnet.logins == 0);

    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return hosting.listed(); }));
    CHECK(hosting.wormnet.game_asked.front().starts_with("Cmd=Create&Name=Ola%12s\xA0game&"));
    CHECK(hosting.wormnet.game_asked.front().contains("&Nick=Ola&"));
    CHECK(hosting.wormnet.game_asked.front().contains("&Chan=AnythingGoes&"));
    CHECK_FALSE(hosting.wormnet.game_asked.front().contains("&Pwd="));

    // A player through the proxy sees the built-in Intermediate and an
    // image landscape of the map library, a cavern by its name.
    LobbyPlayer& ewa = hosting.join("Ewa");
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().step() == lobby::Step::LOBBY);
    CHECK(ewa.client().scheme_builtin() == 2);
    CHECK(ewa.client().scheme() == wh::app::GameSchemes(wh::assets::test::made_builtin_schemes()).builtin(2));
    const auto landscapes = wh::assets::image_landscapes();
    const std::string& map = ewa.client().map().name;
    CHECK(std::ranges::contains(landscapes, map, &wh::assets::ImageLandscape::name));
    CHECK(ewa.client().map().flag == wh::assets::named_map_cavern(map));
    CHECK(ewa.client().player_count() == 2);
    CHECK(logged(hosting.logs, "the game Ola's game is open in #AnythingGoes") == 1);
    CHECK(logged(hosting.logs, std::format("the game Ola's game uses WormNAT2 port {} (id {})",
                                           hosting.proxy.game_port(), GAME_ID)) == 1);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("a WormNET game listed without joining its IRC channel warns in logs and on a toast", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    hosting.wormnet.chat_hangs_up = true;
    HostGame game(hosting.options(), THROUGH_WORMNAT2);
    game.choose_place(IN_ROOM, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK(game.opening());
    std::optional<Toast::Words> said;
    REQUIRE(wh::test::until([&] {
        said = hosting.frame(game);
        return said.has_value();
    }));
    CHECK_FALSE(game.opening());
    CHECK(said == Toast::Words{.heading = "Your game may not be listed",
                               .name = "Ola's game",
                               .reason = "Couldn't join the WormNET channel before listing it."});
    CHECK(logged(hosting.logs, spdlog::level::warn,
                 "the game Ola's game was listed in #AnythingGoes without joining its IRC channel; other players may "
                 "not see it on WormNET") == 1);
}

TEST_CASE("the name and the password typed are the game's, and an emptied name offers the player's again", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    HostGame game(hosting.options(), THROUGH_WORMNAT2);
    game.choose_place(IN_ROOM, "Ola", hosting.ui);
    game.type_name("Rope race");
    game.type_password("secret");
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return hosting.listed(); }));
    CHECK(hosting.wormnet.game_asked.front().starts_with("Cmd=Create&Name=Rope\xA0race&"));
    CHECK(hosting.wormnet.game_asked.front().contains("&Pwd=1&"));

    LobbyPlayer& guessing = hosting.join("Guess", "open sesame");
    REQUIRE(hosting.settle(game, guessing));
    CHECK(guessing.client().end() == lobby::End::WRONG_PASSWORD);
    LobbyPlayer& knowing = hosting.join("Knows", "secret");
    REQUIRE(hosting.settle(game, knowing));
    CHECK(knowing.client().step() == lobby::Step::LOBBY);

    // Opened again, the game before closes: WormNET takes it off, and its
    // player's connection ends. An empty password asks none, and an empty
    // name is the one a player of no name is offered.
    game.type_name("");
    game.type_password("");
    game.open("", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return hosting.wormnet.game_asked.size() == 3 && knowing.gone(); }));
    // The two ride their own connections, so either can reach WormNET first.
    CHECK(hosting.asked("Cmd=Close").starts_with("Cmd=Close&GameID=3410&"));
    const std::string again = hosting.asked("Cmd=Create&Name=Worm");
    CHECK(again.starts_with("Cmd=Create&Name=Worm%12s\xA0game&"));
    CHECK_FALSE(again.contains("&Pwd="));
}

TEST_CASE("names go to WormNET without the spaces at their ends, and a blank one is none typed", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    HostGame game(hosting.options(), THROUGH_WORMNAT2);
    game.choose_place(IN_ROOM, "  Ola ", hosting.ui);
    game.type_name("   ");
    game.open("  Ola ", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return hosting.listed(); }));
    CHECK(hosting.wormnet.game_asked.front().starts_with("Cmd=Create&Name=Ola%12s\xA0game&"));

    game.type_name("  Rope race ");
    game.open("  Ola ", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return !hosting.asked("Cmd=Create&Name=Rope").empty(); }));
    CHECK(hosting.asked("Cmd=Create&Name=Rope").starts_with("Cmd=Create&Name=Rope\xA0race&"));
}

TEST_CASE("the game closes once the menu leaves its lobby, and WormNET takes it off its list", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    HostGame local(hosting.local_options(), THROUGH_WORMNAT2);
    local.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    local.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK_FALSE(local.opening());
    CHECK(local.opened());

    HostGame game(hosting.options(), THROUGH_WORMNAT2);
    game.choose_place(IN_ROOM, "Ola", hosting.ui);
    CHECK_FALSE(game.hosting());
    CHECK_FALSE(game.opening());
    CHECK_FALSE(game.opened());
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK(game.opening());
    CHECK_FALSE(game.opened());
    REQUIRE(hosting.run(game, [&] { return hosting.listed(); }));
    REQUIRE(hosting.run(game, [&] { return !game.opening(); }));
    CHECK(game.opened());
    LobbyPlayer& ewa = hosting.join("Ewa");
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().step() == lobby::Step::LOBBY);
    CHECK(game.hosting());

    // The lobby left, the player's connection ends and WormNET is told,
    // over the frames after; the game is hosted until WormNET was told.
    REQUIRE(hosting.run(game, [&] { return ewa.gone() && hosting.wormnet.game_asked.size() == 2; }, false));
    CHECK(hosting.wormnet.game_asked.back().starts_with("Cmd=Close&GameID=3410&"));
    CHECK(logged(hosting.logs, "the game Ola's game closes") == 1);
    REQUIRE(hosting.run(game, [&] { return !game.hosting(); }, false));

    // Nobody more is taken in.
    LobbyPlayer& late = hosting.join("Late");
    hosting.run_on(game);
    CHECK(late.client().step() != lobby::Step::LOBBY);
}

TEST_CASE("a game that doesn't open says why once, on a toast", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    // Nobody listens where the proxy is asked.
    HostGame game(hosting.options(wh::test::free_port()), THROUGH_WORMNAT2);
    game.choose_place(IN_ROOM, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK(game.opening());
    std::optional<Toast::Words> said;
    REQUIRE(wh::test::until([&] {
        said = hosting.frame(game);
        return said.has_value();
    }));
    CHECK_FALSE(game.opening());
    CHECK_FALSE(game.opened());
    CHECK(said == Toast::Words{.heading = "Your game didn't open",
                               .name = "Ola's game",
                               .reason = "Can't reach the WormNAT2 proxy."});
    CHECK(hosting.wormnet.logins == 0);
    for (int frame = 0; frame < 10; ++frame) {
        CHECK_FALSE(hosting.frame(game).has_value());
    }

    CHECK(hosting.logs.warnings() ==
          std::vector<wh::testing::Logged>{
              {spdlog::level::warn, "the game Ola's game didn't open: Can't reach the WormNAT2 proxy."}});
}

TEST_CASE("with no proxy named, a game hosted reaches nobody and says so", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    HostGame game(wh::app::HostingOptions{}, THROUGH_WORMNAT2);
    game.choose_place(IN_ROOM, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK(game.opening());
    std::optional<Toast::Words> said;
    REQUIRE(wh::test::until([&] {
        said = hosting.frame(game);
        return said.has_value();
    }));
    CHECK_FALSE(game.opening());
    CHECK_FALSE(game.opened());
    CHECK(said.value_or(Toast::Words{}).reason == "Can't reach the WormNAT2 proxy.");
    CHECK(hosting.wormnet.logins == 0);
}

TEST_CASE("cancelling HostGame while opening stops the game before it enters the lobby", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    hosting.proxy.silent = true;
    HostGame game(hosting.options(), THROUGH_WORMNAT2);
    game.choose_place(IN_ROOM, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK(game.opening());
    REQUIRE(wh::test::until([&] {
        std::ignore = hosting.frame(game);
        return hosting.proxy.hosts == 1;
    }));
    CHECK(game.opening());

    game.cancel(hosting.ui);
    CHECK_FALSE(game.opening());
    CHECK_FALSE(game.opened());
    CHECK(hosting.wormnet.game_asked.empty());
}

TEST_CASE("cancelling HostGame while WormNET lists it takes the game off the list", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    HostGame game(hosting.options(), THROUGH_WORMNAT2);
    game.choose_place(IN_ROOM, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    // Frames until WormNET has the Create request, leaving its answer unread.
    REQUIRE(wh::test::until([&] {
        hosting.wormnet.update();
        hosting.proxy.update();
        if (!hosting.wormnet.game_asked.empty()) {
            return true;
        }
        std::ignore = game.follow(hosting.ui, true, hosting.now_ms);
        hosting.now_ms += FRAME_MS;
        return false;
    }));
    REQUIRE(hosting.wormnet.game_asked.size() == 1);
    CHECK(hosting.wormnet.game_asked.front().starts_with("Cmd=Create&"));
    CHECK(game.opening());

    game.cancel(hosting.ui);
    CHECK_FALSE(game.opening());
    CHECK_FALSE(game.opened());
    REQUIRE(hosting.run(game, [&] { return hosting.wormnet.game_asked.size() == 2; }));
    CHECK(hosting.wormnet.game_asked.back().starts_with(std::format("Cmd=Close&GameID={}&", GAME_ID)));
    REQUIRE(hosting.run(game, [&] { return !game.hosting(); }));
    CHECK(logged(hosting.logs, "the game Ola's game closes") == 1);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("a game hosted on the local network is found there by the player's name, and its players join it", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game(wh::app::HostingOptions{options}, THROUGH_WORMNAT2);
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.type_password("secret");
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK(game.hosting());
    // Cancelling only closes an opening game.
    game.cancel(hosting.ui);
    CHECK(game.opened());

    // It opens at once, and everyone on the local network is told of it.
    const lan::Game record{
        .name = "Ola's game", .host = "Ola", .password = true, .joinable = true, .port = options.game_at.port};
    CHECK(hosting.next_announced() == record);
    // A list there finds it at its own port.
    wh::wormnet::GameList list({.host = {}, .name = "Skipper", .local_query = options.local_answer_at});
    REQUIRE(hosting.run(game, [&] {
        list.update(static_cast<std::int64_t>(hosting.now_ms));
        return !list.games().empty();
    }));
    CHECK(list.games().front().name == "Ola's game");
    CHECK(list.games().front().local_network);
    CHECK(list.games().front().port == options.game_at.port);

    // Its players come to its port, with the password.
    LobbyPlayer& guessing = hosting.join_locally("Guess", options.game_at.port, "open sesame");
    REQUIRE(hosting.settle(game, guessing));
    CHECK(guessing.client().end() == lobby::End::WRONG_PASSWORD);
    LobbyPlayer& knowing = hosting.join_locally("Knows", options.game_at.port, "secret");
    REQUIRE(hosting.settle(game, knowing));
    CHECK(knowing.client().step() == lobby::Step::LOBBY);
    CHECK(knowing.client().player_count() == 2);
    CHECK(logged(hosting.logs, "the game Ola's game opens on the local network") == 1);
    CHECK(logged(hosting.logs, "the game Ola's game is open on the local network") == 1);

    // Neither WormNET nor the proxy is asked anything.
    CHECK(hosting.wormnet.logins == 0);
    CHECK(hosting.wormnet.game_asked.empty());
    CHECK(hosting.proxy.hosts == 0);

    // The lobby left, the game is gone at once: its player's connection
    // ends, and it answers no more.
    REQUIRE(hosting.run(game, [&] { return knowing.gone(); }, false));
    CHECK_FALSE(game.hosting());
    CHECK(logged(hosting.logs, "the game Ola's game closes") == 1);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("a player the lobby turns away is logged, and told of on a toast, with why", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game(wh::app::HostingOptions{options}, THROUGH_WORMNAT2);
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);

    // Frames until `player`'s join ended, in the lobby or not; what the
    // toasts said meanwhile.
    const auto toasts_until_settled = [&](const LobbyPlayer& player) {
        std::vector<Toast::Words> said;
        REQUIRE(wh::test::until([&] {
            if (std::optional<Toast::Words> words = hosting.frame(game)) {
                said.push_back(*std::move(words));
            }
            return player.client().step() == lobby::Step::LOBBY || player.client().step() == lobby::Step::ENDED;
        }));
        return said;
    };

    // On one computer, with the same name in both games.
    const LobbyPlayer& same = hosting.join_locally("Ola", options.game_at.port, std::nullopt);
    CHECK(toasts_until_settled(same) ==
          std::vector<Toast::Words>{
              {.heading = "A player couldn't join", .name = "Ola", .reason = "It has the same name as you."}});
    CHECK(same.client().end() == lobby::End::NICK_REFUSED);
    CHECK(logged(hosting.logs, spdlog::level::info,
                 "Ola at 127.0.0.1 couldn't join the game Ola's game: It has the same name as you.") == 1);

    // A name the game doesn't take isn't shown, as one with a line break
    // would break the log's line: the address is.
    const LobbyPlayer& nameless = hosting.join_locally("a\nb", options.game_at.port, std::nullopt);
    CHECK(toasts_until_settled(nameless) ==
          std::vector<Toast::Words>{{.heading = "A player couldn't join",
                                     .name = "127.0.0.1",
                                     .reason = "Its name is empty, or has a letter the game doesn't take."}});
    CHECK(nameless.client().end() == lobby::End::NICK_REFUSED);
    CHECK(logged(hosting.logs, spdlog::level::info,
                 "a player at 127.0.0.1 couldn't join the game Ola's game: Its name is empty, or has a letter the "
                 "game doesn't take.") == 1);

    // A player taken is told of by nothing.
    const LobbyPlayer& ewa = hosting.join_locally("Ewa", options.game_at.port, std::nullopt);
    CHECK(toasts_until_settled(ewa).empty());
    CHECK(ewa.client().step() == lobby::Step::LOBBY);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("a game on the local network whose lists' port another program has says why, once, on a toast", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const auto taken = UdpSocket::open({.address = wh::network::LOOPBACK, .port = hosting.answer_port});
    REQUIRE(taken.has_value());
    HostGame game(hosting.local_options(), THROUGH_WORMNAT2);
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK(hosting.frame(game) == Toast::Words{.heading = "Your game didn't open",
                                              .name = "Ola's game",
                                              .reason = "Another program on this computer already answers the "
                                                        "local network's game lists."});
    CHECK_FALSE(hosting.frame(game).has_value());
    CHECK(hosting.proxy.hosts == 0);
}

TEST_CASE("Host a game says how a game on the local network is listed, and how a room's is, with its WormNAT2 switch",
          "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::ui::Key;
    Hosting hosting;
    HostGame game(hosting.options(), THROUGH_WORMNAT2);
    SECTION("on the local network") {
        game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
        const wh::app::MenuScreen menu = hosting.host_game_page();
        CHECK(hosting.shows("host-local-note"));
        CHECK_FALSE(hosting.shows("host-wormnet-note"));
        // No WormNAT2 switch to stop at on the local network.
        CHECK_FALSE(hosting.shows("host-wormnat2"));
        CHECK(hosting.shows("host-rules"));
        CHECK(hosting.shows("host-rules-wa-note"));
        CHECK_FALSE(hosting.shows("host-rules-wormhead-note"));
        REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "host-password"));
        CHECK(hosting.pressed(Key::DOWN) == "host-rules");
        CHECK(hosting.pressed(Key::DOWN) == "host-open");
        CHECK(hosting.pressed(Key::UP) == "host-rules");
        CHECK(hosting.pressed(Key::UP) == "host-password");

        // Switching to WORMHEAD rules updates the note and keeps direct
        // navigation between Rules and HOST GAME.
        CHECK(hosting.pressed(Key::DOWN) == "host-rules");
        CHECK(hosting.shows("host-about-rules"));
        CHECK(hosting.shows("host-help-rules"));
        std::ignore = hosting.ui.take_actions();
        CHECK(hosting.pressed(Key::RIGHT) == "host-rules");
        CHECK(hosting.ui.take_actions() == std::vector<std::string>{"host:rules:wormhead"});
        game.choose_rules(true, hosting.ui);
        hosting.ui.update({.width = WIDE, .height = TALL});
        CHECK(hosting.shows("host-rules-wormhead-note"));
        CHECK_FALSE(hosting.shows("host-rules-wa-note"));
        CHECK(hosting.pressed(Key::DOWN) == "host-open");
        CHECK(hosting.pressed(Key::UP) == "host-rules");
        CHECK(hosting.pressed(Key::UP) == "host-password");

        // Switching back to WA compatibility restores the WA note.
        REQUIRE(hosting.pressed(Key::DOWN) == "host-rules");
        std::ignore = hosting.ui.take_actions();
        CHECK(hosting.pressed(Key::LEFT) == "host-rules");
        CHECK(hosting.ui.take_actions() == std::vector<std::string>{"host:rules:wa"});
        game.choose_rules(false, hosting.ui);
        hosting.ui.update({.width = WIDE, .height = TALL});
        CHECK(hosting.shows("host-rules-wa-note"));
        CHECK_FALSE(hosting.shows("host-rules-wormhead-note"));
        CHECK(hosting.pressed(Key::DOWN) == "host-open");
        CHECK(hosting.pressed(Key::UP) == "host-rules");
    }

    SECTION("in a room") {
        game.choose_place(IN_ROOM, "Ola", hosting.ui);
        const wh::app::MenuScreen menu = hosting.host_game_page();
        CHECK(hosting.shows("host-wormnet-note"));
        CHECK_FALSE(hosting.shows("host-local-note"));
        // The switch sits under the password, on as the settings have it.
        CHECK(hosting.shows("host-wormnat2-note"));
        CHECK_FALSE(hosting.shows("host-direct-note"));
        REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "host-password"));
        CHECK(hosting.pressed(Key::DOWN) == "host-wormnat2");
        CHECK(hosting.pressed(Key::DOWN) == "host-rules");
        CHECK(hosting.pressed(Key::DOWN) == "host-open");
        // The card on HOST GAME says the players come through the proxy.
        CHECK(hosting.shows("host-about-through"));
        CHECK_FALSE(hosting.shows("host-about-direct"));
        CHECK(hosting.pressed(Key::UP) == "host-rules");
        CHECK(hosting.pressed(Key::UP) == "host-wormnat2");
        // A name typed, as the app hears it from the field, stays in the
        // field as the switch shows the page again.
        game.type_name("Rope race");
        std::ignore = hosting.ui.take_actions();
        // Left asks for it off, and the page shows it off once it is.
        CHECK(hosting.pressed(Key::LEFT) == "host-wormnat2");
        CHECK(hosting.ui.take_actions() == std::vector<std::string>{"host:wormnat2:off"});
        game.choose_wormnat2(false, hosting.ui);
        hosting.ui.update({.width = WIDE, .height = TALL});
        CHECK(hosting.shows("host-direct-note"));
        CHECK_FALSE(hosting.shows("host-wormnat2-note"));
        // The note names the game's own port: the digits of one over a
        // thousand, wider than a port of one digit's.
        const std::optional<wh::rmlui::PageBox> port = hosting.ui.box("menu", "host-direct-port");
        REQUIRE(port.has_value());
        CHECK(hosting.pressed(Key::DOWN) == "host-rules");
        CHECK(hosting.pressed(Key::DOWN) == "host-open");
        CHECK(hosting.shows("host-about-direct"));
        CHECK_FALSE(hosting.shows("host-about-through"));
        // Under WORMHEAD rules in a room, focus stops at WormNAT2 and Rules
        // in order, and HOST GAME stays above the footer at 640x480.
        game.choose_rules(true, hosting.ui);
        hosting.ui.update({.width = WIDE, .height = TALL});
        CHECK(hosting.shows("host-rules-wormhead-note"));
        const std::optional<wh::rmlui::PageBox> wide_open_box = hosting.ui.box("menu", "host-open");
        REQUIRE(wide_open_box.has_value());
        hosting.ui.update({.width = 640, .height = 480});
        const std::optional<wh::rmlui::PageBox> open_box = hosting.ui.box("menu", "host-open");
        const std::optional<wh::rmlui::PageBox> face_box = hosting.ui.box("menu", "host-window-face");
        const std::optional<wh::rmlui::PageBox> foot_box = hosting.ui.box("menu", "host-page-foot");
        REQUIRE(open_box.has_value());
        REQUIRE(face_box.has_value());
        REQUIRE(foot_box.has_value());
        CHECK(open_box.value().height == wide_open_box.value().height);
        CHECK(open_box.value().top + open_box.value().height <= face_box.value().top + face_box.value().height);
        CHECK(open_box.value().top + open_box.value().height <= foot_box.value().top);
        hosting.ui.update({.width = WIDE, .height = TALL});
        CHECK(hosting.pressed(Key::UP) == "host-rules");
        CHECK(hosting.pressed(Key::UP) == "host-wormnat2");
        std::ignore = hosting.ui.take_actions();
        CHECK(hosting.pressed(Key::DOWN) == "host-rules");
        CHECK(hosting.pressed(Key::LEFT) == "host-rules");
        CHECK(hosting.ui.take_actions() == std::vector<std::string>{"host:rules:wa"});
        game.choose_rules(false, hosting.ui);
        hosting.ui.update({.width = WIDE, .height = TALL});
        CHECK(hosting.shows("host-rules-wa-note"));
        REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "host-name"));
        CHECK(hosting.ui.apply(wh::ui::TextTyped{.text = "!"}));
        CHECK(hosting.ui.take_actions() == std::vector<std::string>{"host:name:Rope race!"});
        CHECK(hosting.pressed(Key::DOWN) == "host-password");
        CHECK(hosting.pressed(Key::DOWN) == "host-wormnat2");
        CHECK(hosting.pressed(Key::RIGHT) == "host-wormnat2");
        CHECK(hosting.ui.take_actions() == std::vector<std::string>{"host:wormnat2:on"});

        wh::app::show_host_game(hosting.ui, {.room = "#AnythingGoes",
                                             .name = "Rope race",
                                             .password = {},
                                             .wormnat2 = false,
                                             .port = 7,
                                             .opening = std::nullopt});
        hosting.ui.update({.width = WIDE, .height = TALL});
        const std::optional<wh::rmlui::PageBox> one_digit = hosting.ui.box("menu", "host-direct-port");
        REQUIRE(one_digit.has_value());
        CHECK(port.value().width > one_digit.value().width);
    }

    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE(
    "a game hosted directly in a room is listed at this machine's address and its own port, and players come "
    "straight to it",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.options();
    HostGame game(wh::app::HostingOptions(options), !THROUGH_WORMNAT2);
    game.choose_place(IN_ROOM, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK(game.opening());
    const wh::app::MenuScreen menu = hosting.lobby_page();
    REQUIRE(hosting.run(
        game, [&] { return logged(hosting.logs, "the game Ola's game is open in #AnythingGoes at 192.0.2.7") == 1; }));
    CHECK_FALSE(game.opening());
    CHECK(logged(hosting.logs, "the game Ola's game opens in #AnythingGoes, hosted directly") == 1);
    CHECK(hosting.asked("Cmd=Create").contains(std::format("&HostIP=192.0.2.7:{}&", options.game_at.port)));
    CHECK(hosting.proxy.hosts == 0);
    // The lobby says the players come straight here.
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(hosting.shows("lobby-direct-help"));
    CHECK_FALSE(hosting.shows("lobby-wormnet-help"));

    LobbyPlayer& ewa = hosting.join_at("Ewa", options.game_at.port);
    REQUIRE(hosting.settle(game, ewa));
    CHECK(ewa.client().step() == lobby::Step::LOBBY);

    // Switched on again, the next game goes through the proxy.
    game.choose_wormnat2(true, hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return hosting.proxy.hosts == 1 && hosting.wormnet.game_asked.size() == 3; }));
    CHECK(hosting.asked("Cmd=Close").starts_with("Cmd=Close&GameID=3410&"));
    const std::string through = std::format("&HostIP=127.0.0.1:{}&", hosting.proxy.game_port());
    CHECK(std::ranges::any_of(hosting.wormnet.game_asked,
                              [&](const std::string& asked) { return asked.contains(through); }));
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("a game hosted directly with no address of this machine's picked takes its connection's", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    wh::app::HostingOptions options = hosting.options();
    SECTION("this machine's addresses not looked up") { options.own_addresses = std::nullopt; }

    SECTION("only private ones, as behind a router") { options.own_addresses = wh::test::looked_up("192.168.1.5"); }

    // The connection to WormNET is on 127.0.0.1 here, which is never listed.
    HostGame game(std::move(options), !THROUGH_WORMNAT2);
    game.choose_place(IN_ROOM, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK(game.opening());
    std::optional<Toast::Words> said;
    REQUIRE(wh::test::until([&] {
        said = hosting.frame(game);
        return said.has_value();
    }));
    CHECK_FALSE(game.opening());
    CHECK(said.value_or(Toast::Words{}).reason == "This computer has no address WormNET can list the game at.");
    CHECK(hosting.wormnet.logins == 1);
    CHECK(hosting.wormnet.game_asked.empty());
    CHECK(hosting.proxy.hosts == 0);
}

TEST_CASE("the lobby page shows the teams the players bring and the lines they say", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game{wh::app::HostingOptions(options), THROUGH_WORMNAT2};
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    LobbyPlayer& ewa = hosting.join_locally("Ewa", options.game_at.port, std::nullopt);
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().step() == lobby::Step::LOBBY);
    // Laid out as the frame draws it.
    const auto shows = [&](std::string_view id) {
        hosting.ui.update({.width = WIDE, .height = TALL});
        return hosting.shows(id);
    };
    // The first place is the host's Add your team.
    CHECK(shows("team-0"));
    CHECK_FALSE(shows("team-1"));
    CHECK(shows("lobby-no-chat"));

    REQUIRE(ewa.client().bring_team(0, stored_team("Robaki")));
    ewa.say("GLB:Ewa:ALL:hello");
    REQUIRE(hosting.run(game, [&] { return shows("team-1") && !shows("lobby-no-chat"); }));
    CHECK_FALSE(shows("team-2"));

    // The page's text can't be read, but its width can: the Match panel's
    // scheme and map are as wide as the scheme and map the player was told.
    const auto width = [&](std::string_view id) {
        hosting.ui.update({.width = WIDE, .height = TALL});
        const std::optional<wh::rmlui::PageBox> box = hosting.ui.box("menu", id);
        REQUIRE(box.has_value());
        return box->width;
    };
    const int scheme_width = width("match-scheme-name");
    const int map_width = width("match-map-name");
    CHECK(scheme_width > 0);
    CHECK(map_width > 0);
    wh::app::LobbyShown told;
    told.scheme = {.builtin = ewa.client().scheme_builtin(),
                   .modified = ewa.client().scheme_modified(),
                   .body = ewa.client().scheme()};
    told.map = ewa.client().map().name;
    wh::rmlui::PageValues values;
    wh::app::show_lobby(hosting.ui, told, values);
    CHECK(width("match-scheme-name") == scheme_width);
    CHECK(width("match-map-name") == map_width);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("the host brings its saved teams into the lobby, as WA.exe's host does, and the players see them", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game{wh::app::HostingOptions(options), THROUGH_WORMNAT2};
    const auto saved = [](std::string_view name, std::uint8_t cpu_level) {
        wh::assets::Team team;
        team.name = wh::assets::make_team_name(name);
        team.cpu_level = cpu_level;
        return team;
    };
    // With no game, nothing goes in.
    CHECK(game.teams().empty());
    CHECK_FALSE(game.bring_team(0, saved("Robaki", 0), hosting.ui).has_value());
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    LobbyPlayer& ewa = hosting.join_locally("Ewa", options.game_at.port, std::nullopt);
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().step() == lobby::Step::LOBBY);

    // A player's team first: the host's takes the next place, in the first
    // free colour, with as many worms as the lobby gives a team.
    REQUIRE(ewa.client().bring_team(0, stored_team("Glisty")));
    REQUIRE(hosting.run(game, [&] { return game.teams().size() == 1; }));
    CHECK(game.bring_team(3, saved("Robaki", 0), hosting.ui) == std::size_t{1});
    REQUIRE(game.teams().size() == 2);
    CHECK(game.teams()[1].name == "Robaki");
    CHECK(game.teams()[1].owner == "Ola");
    CHECK(game.teams()[1].colour == 1);
    CHECK(game.teams()[1].worms == 3);
    REQUIRE(hosting.run(game, [&] { return ewa.client().teams().size() == 2; }));
    CHECK(lobby::team_text(ewa.client().teams()[1].data, lobby::team::NAME) == "Robaki");
    CHECK(logged(hosting.logs, "the team Robaki goes into the game Ola's game") == 1);
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(hosting.shows("team-1"));

    // A second team of the host's takes its colour. One of a name in the
    // lobby, the player's too, stays out, and a computer team, as WA.exe's
    // host keeps them out.
    CHECK(game.bring_team(4, saved("Krety", 0), hosting.ui) == std::size_t{2});
    CHECK(game.teams()[2].colour == 1);
    CHECK_FALSE(game.bring_team(5, saved("Glisty", 0), hosting.ui).has_value());
    CHECK_FALSE(game.bring_team(6, saved("CPU 1", 2), hosting.ui).has_value());
    // A place no team file has.
    CHECK_FALSE(game.bring_team(256, saved("Pedraki", 0), hosting.ui).has_value());
    CHECK(game.teams().size() == 3);

    // The player's team taken back, the next one takes its place, the first.
    REQUIRE(ewa.take_back_team());
    REQUIRE(hosting.run(game, [&] { return game.teams().size() == 2; }));
    CHECK(game.bring_team(7, saved("Pedraki", 0), hosting.ui) == std::size_t{0});
    CHECK(game.teams().front().name == "Pedraki");

    // Six fill the lobby.
    for (const std::string_view name : {"Mrowki", "Slimaki", "Zuki"}) {
        CHECK(game.bring_team(8, saved(name, 0), hosting.ui).has_value());
    }
    CHECK_FALSE(game.bring_team(9, saved("Osy", 0), hosting.ui).has_value());
    CHECK(game.teams().size() == 6);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE(
    "the host sets any team's colour, worms and handicap and takes it out, as WA.exe's host does, and the "
    "players see it",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game{wh::app::HostingOptions(options), THROUGH_WORMNAT2};
    // With no game, no team opens and nothing changes.
    CHECK_FALSE(game.open_team(0, hosting.ui).has_value());
    game.step_colour(1, hosting.ui);
    CHECK_FALSE(game.take_out_team(hosting.ui).has_value());
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    LobbyPlayer& ewa = hosting.join_locally("Ewa", options.game_at.port, std::nullopt);
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().step() == lobby::Step::LOBBY);
    REQUIRE(ewa.client().bring_team(0, stored_team("Glisty")));
    REQUIRE(hosting.run(game, [&] { return game.teams().size() == 1; }));
    wh::assets::Team robaki;
    robaki.name = wh::assets::make_team_name("Robaki");
    REQUIRE(game.bring_team(0, robaki, hosting.ui) == std::size_t{1});
    const auto shows = [&](std::string_view id) {
        hosting.ui.update({.width = WIDE, .height = TALL});
        return hosting.shows(id);
    };
    CHECK_FALSE(shows("lobby-team-colour"));
    // Nothing is open, so nothing steps.
    game.step_worms(1, hosting.ui);
    CHECK(game.teams()[0].worms == 3);
    // A slot no team is in opens nothing.
    CHECK_FALSE(game.open_team(5, hosting.ui).has_value());

    // The player's team, by its slot: its controls show, its Colour lit.
    CHECK(game.open_team(game.teams()[0].slot, hosting.ui) == "lobby-team-colour");
    CHECK(shows("lobby-team-colour"));
    game.step_colour(1, hosting.ui);
    game.step_worms(1, hosting.ui);
    game.step_handicap(-1, hosting.ui);
    CHECK(game.teams()[0].colour == 1);
    CHECK(game.teams()[0].worms == 4);
    CHECK(game.teams()[0].handicap == -1);
    // The player sees the host's changes to its team.
    REQUIRE(hosting.run(game, [&] {
        const auto teams = ewa.client().teams();
        return !teams.empty() && teams[0].data[lobby::team::COLOUR] == 1 && teams[0].data[lobby::team::WORMS] == 4 &&
               static_cast<std::int8_t>(teams[0].data[lobby::team::HANDICAP]) == -1;
    }));

    // The colour and the handicap go round, the worms stay at their ends.
    game.step_colour(-1, hosting.ui);
    game.step_colour(-1, hosting.ui);
    game.step_handicap(-1, hosting.ui);
    CHECK(game.teams()[0].colour == 5);
    CHECK(game.teams()[0].handicap == 1);
    for (int step = 0; step < 10; ++step) {
        game.step_worms(1, hosting.ui);
    }
    CHECK(game.teams()[0].worms == 8);

    // A press on another team's row opens that one; on the open one's, puts
    // the controls away.
    CHECK(game.open_team(game.teams()[1].slot, hosting.ui) == "lobby-team-colour");
    game.step_colour(1, hosting.ui);
    CHECK(game.teams()[1].colour == 2);
    CHECK(game.teams()[0].colour == 5);
    CHECK_FALSE(game.open_team(game.teams()[1].slot, hosting.ui).has_value());
    CHECK_FALSE(shows("lobby-team-colour"));
    game.step_colour(1, hosting.ui);
    CHECK(game.teams()[1].colour == 2);

    // Any team goes out, the player's too: the place it left is lit.
    REQUIRE(game.open_team(game.teams()[0].slot, hosting.ui).has_value());
    CHECK(game.take_out_team(hosting.ui) == "team-0");
    REQUIRE(game.teams().size() == 1);
    CHECK(game.teams()[0].name == "Robaki");
    CHECK_FALSE(shows("lobby-team-colour"));
    CHECK(logged(hosting.logs, "the team Glisty leaves the game Ola's game") == 1);
    REQUIRE(hosting.run(game, [&] { return ewa.client().teams().size() == 1; }));
    CHECK_FALSE(game.take_out_team(hosting.ui).has_value());

    // The open team's controls go as its player takes it back.
    REQUIRE(ewa.client().bring_team(1, stored_team("Krety")));
    REQUIRE(hosting.run(game, [&] { return game.teams().size() == 2; }));
    const std::size_t krety = game.teams()[0].name == "Krety" ? 0 : 1;
    // One of them lit, the place it left takes the focus.
    REQUIRE(game.open_team(game.teams()[krety].slot, hosting.ui).has_value());
    hosting.ui.refresh();
    REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "lobby-team-worms"));
    REQUIRE(ewa.take_back_team());
    REQUIRE(hosting.run(game, [&] { return game.teams().size() == 1; }));
    CHECK_FALSE(shows("lobby-team-colour"));
    CHECK(wh::app::MenuScreen::focused(hosting.ui) == std::format("team-{}", krety));
    game.step_colour(1, hosting.ui);
    CHECK(game.teams()[0].colour == 2);

    // With its row lit instead, the focus stays where it is.
    REQUIRE(ewa.client().bring_team(1, stored_team("Krety")));
    REQUIRE(hosting.run(game, [&] { return game.teams().size() == 2; }));
    const std::size_t again = game.teams()[0].name == "Krety" ? 0 : 1;
    REQUIRE(game.open_team(game.teams()[again].slot, hosting.ui).has_value());
    hosting.ui.refresh();
    REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "tab-game"));
    REQUIRE(ewa.take_back_team());
    REQUIRE(hosting.run(game, [&] { return game.teams().size() == 1; }));
    CHECK(wh::app::MenuScreen::focused(hosting.ui) == "tab-game");
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("once the game started, a team's row opens nothing, and Take out takes no team out", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game{wh::app::HostingOptions(options), THROUGH_WORMNAT2};
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    wh::assets::Team robaki;
    robaki.name = wh::assets::make_team_name("Robaki");
    // The host alone, with a team in, may start.
    REQUIRE(hosting.run(game, [&] { return game.bring_team(0, robaki, hosting.ui).has_value(); }));
    const wh::wormnet::LobbyTeamRow team = game.teams().front();
    REQUIRE(game.open_team(team.slot, hosting.ui) == "lobby-team-colour");
    hosting.ui.refresh();
    REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "lobby-team-worms"));

    game.start({}, ANY_RANDOM, hosting.ui);
    REQUIRE(logged(hosting.logs, "the game Ola's game starts") == 1);
    // Its controls go, and their place's row takes the focus.
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(hosting.shows("lobby-team-colour"));
    CHECK(wh::app::MenuScreen::focused(hosting.ui) == "team-0");

    CHECK_FALSE(game.open_team(team.slot, hosting.ui).has_value());
    game.step_colour(1, hosting.ui);
    game.step_worms(1, hosting.ui);
    CHECK_FALSE(game.take_out_team(hosting.ui).has_value());
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(hosting.shows("lobby-team-colour"));
    CHECK(game.teams() == std::vector<wh::wormnet::LobbyTeamRow>{team});
    CHECK(logged(hosting.logs, "the team Robaki leaves the game Ola's game") == 0);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("the host's line from Say goes to the players, and shows in the chat", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game{wh::app::HostingOptions(options), THROUGH_WORMNAT2};
    // With no game, a line goes nowhere.
    game.type_line("anyone?");
    game.say_line("anyone?", hosting.ui);
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    LobbyPlayer& ewa = hosting.join_locally("Ewa", options.game_at.port, std::nullopt);
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().step() == lobby::Step::LOBBY);

    game.type_line("/me waves");
    game.say_line("/me waves", hosting.ui);
    game.say_line("/msg Ewa psst", hosting.ui);
    REQUIRE(hosting.run(game, [&] { return ewa.client().chat().size() == 2; }));
    CHECK(ewa.client().chat().front().type == "SYS");
    CHECK(ewa.client().chat().front().text == "Ola waves");
    CHECK(ewa.client().chat().back().type == "PRV");
    CHECK(ewa.client().chat().back().to == "Ewa");
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(hosting.shows("lobby-no-chat"));
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("the lobby's X turns the host's ready over, and Menu starts the game once everyone is ready", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game{wh::app::HostingOptions(options), THROUGH_WORMNAT2};
    // With no game, neither does anything, and no round is played.
    game.press_ready(hosting.ui);
    game.start({}, ANY_RANDOM, hosting.ui);
    CHECK(game.round() == nullptr);
    CHECK_FALSE(game.round_played({}, hosting.ui));
    CHECK_FALSE(game.round_refused("Computer teams don't play online yet.", hosting.ui));
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    // A game folder with a table for every landscape the game may open on.
    const wh::testing::TempFolder folder("host-start");
    for (const auto& landscape : wh::assets::image_landscapes()) {
        const std::filesystem::path table =
            folder.root() / "DATA" / "ImgHoles" / (std::string(landscape.name) + ".bin");
        std::filesystem::create_directories(table.parent_path());
        std::ofstream(table, std::ios::binary) << std::string(IMGHOLES_TABLE_SIZE, IMGHOLES_SPAWN_POINTS);
    }
    REQUIRE(wh::filesystem::GameFolder(folder.root()).write("WA.exe", wh::assets::test::builtin_schemes_program()));
    constexpr std::uint32_t RANDOM = 0x1234'5678;
    game.open("Ola", folder.root(), hosting.builtins, RANDOM, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    // Open, with no round yet: still nothing.
    CHECK_FALSE(game.round_played({}, hosting.ui));
    CHECK_FALSE(game.round_refused("Computer teams don't play online yet.", hosting.ui));
    const auto pressed = [&](wh::ui::Key key) {
        std::ignore = hosting.ui.take_actions();
        std::ignore = hosting.ui.apply(wh::ui::KeyChanged{.key = key, .down = true});
        std::ignore = hosting.ui.apply(wh::ui::KeyChanged{.key = key, .down = false});
        return hosting.ui.take_actions();
    };
    CHECK(pressed(wh::ui::Key::F6) == std::vector<std::string>{std::string(wh::app::READY_ACTION)});
    CHECK(pressed(wh::ui::Key::F7) == std::vector<std::string>{std::string(wh::app::START_ACTION)});
    CHECK(hosting.shows("lobby-ready"));
    CHECK(hosting.shows("lobby-start"));

    LobbyPlayer& ewa = hosting.join_locally("Ewa", options.game_at.port, std::nullopt);
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().step() == lobby::Step::LOBBY);
    // No team in: the switch takes no press, and START waits.
    game.press_ready(hosting.ui);
    game.start({}, ANY_RANDOM, hosting.ui);
    hosting.run_on(game);
    CHECK(ewa.client().rows()[0][lobby::row::READY] == 0);
    CHECK(ewa.client().end() == lobby::End::NONE);

    REQUIRE(ewa.client().bring_team(0, stored_team("Robaki")));
    REQUIRE(hosting.run(game, [&] { return ewa.client().can_press_ready(); }));
    game.press_ready(hosting.ui);
    REQUIRE(hosting.run(game, [&] { return ewa.client().rows()[0][lobby::row::READY] != 0; }));
    // Ewa isn't ready yet.
    game.start({}, ANY_RANDOM, hosting.ui);
    hosting.run_on(game);
    CHECK(ewa.client().end() == lobby::End::NONE);

    REQUIRE(ewa.client().press_ready());
    REQUIRE(hosting.run(game, [&] { return ewa.client().own_ready(); }));
    hosting.run_on(game);
    // The seed is the one the map's table in the game folder picked from the
    // random bits as the game opened, whatever START's.
    const std::string& map = ewa.client().map().name;
    REQUIRE_FALSE(map.empty());
    const std::uint32_t seed = wh::match_setup::named_map_seed(wh::filesystem::GameFolder(folder.root()), map, RANDOM);
    REQUIRE(seed != RANDOM);
    CHECK(game.map_seed() == seed);
    game.start(folder.root(), ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return ewa.client().end() == lobby::End::STARTED; }));
    REQUIRE(ewa.client().start().has_value());
    CHECK(static_cast<std::uint32_t>(ewa.client().start().value().seed) == seed);
    CHECK(logged(hosting.logs, "the game Ola's game starts") == 1);

    // Once the player's connection has sent what it held, the round is handed
    // over, on it. One this machine can't play goes back as one that didn't
    // end: the game closes, and a toast says why.
    REQUIRE(hosting.run(game, [&] { return game.round() != nullptr; }));
    const wh::wormnet::LobbyRound* const handed = game.round();
    REQUIRE(handed != nullptr);
    CHECK(handed->links.size() == 1);
    CHECK(handed->choices.seed == seed);
    CHECK(game.round_refused("Computer teams don't play online yet.", hosting.ui) ==
          Toast::Words{
              .heading = "Your game closed", .name = "Ola's game", .reason = "Computer teams don't play online yet."});
    CHECK(game.round() == nullptr);
    CHECK(logged(hosting.logs, "a round of the game Ola's game didn't end") == 1);
    CHECK(logged(hosting.logs, "the game Ola's game closes") == 1);
    REQUIRE(hosting.run(game, [&] { return ewa.gone(); }));
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE(
    "the host's map chosen from the Map library goes to every player, takes the ready flags back, and START "
    "gives it the seed its card showed",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game{wh::app::HostingOptions(options), THROUGH_WORMNAT2};
    constexpr std::uint32_t SEED = 0x2468'ACE0;
    const wh::game::LibraryMap tech{.name = "Tech", .seed = SEED};
    // With no game, a map chosen goes nowhere.
    game.choose_library_map(tech, hosting.ui);
    CHECK(game.map_name().empty());
    CHECK_FALSE(game.map_seed().has_value());
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    // The game opens on a map of the library, with its seed picked: with
    // no table in the game folder, the random bits.
    CHECK_FALSE(game.map_name().empty());
    CHECK(game.map_seed() == ANY_RANDOM);

    LobbyPlayer& ewa = hosting.join_locally("Ewa", options.game_at.port, std::nullopt);
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().bring_team(0, stored_team("Robaki")));
    REQUIRE(hosting.run(game, [&] { return ewa.client().can_press_ready(); }));
    game.press_ready(hosting.ui);
    REQUIRE(ewa.client().press_ready());
    REQUIRE(
        hosting.run(game, [&] { return ewa.client().own_ready() && ewa.client().rows()[0][lobby::row::READY] != 0; }));

    // Chosen, Ewa gets its name, a cavern as WA's list marks it. Every ready
    // flag goes back, the host's on its side only as WA.exe's host clears
    // it, and both on Ewa's as WA.exe's guest clears them. The host's switch
    // turns its flag on again, and Ewa sees it.
    game.choose_library_map(tech, hosting.ui);
    CHECK(game.map_name() == "Tech");
    CHECK(game.map_seed() == SEED);
    REQUIRE(hosting.run(game, [&] { return ewa.client().map().name == "Tech"; }));
    CHECK(ewa.client().map().flag);
    CHECK_FALSE(ewa.client().own_ready());
    CHECK(ewa.client().rows()[0][lobby::row::READY] == 0);
    CHECK(logged(hosting.logs, "the game Ola's game plays on the library's Tech") == 1);
    game.press_ready(hosting.ui);
    REQUIRE(hosting.run(game, [&] { return ewa.client().rows()[0][lobby::row::READY] != 0; }));

    // START sends the seed picked as the map was chosen, whatever the
    // random bits.
    REQUIRE(ewa.client().press_ready());
    REQUIRE(
        hosting.run(game, [&] { return ewa.client().own_ready() && ewa.client().rows()[0][lobby::row::READY] != 0; }));
    hosting.run_on(game);
    game.start({}, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return ewa.client().end() == lobby::End::STARTED; }));
    REQUIRE(ewa.client().start().has_value());
    CHECK(static_cast<std::uint32_t>(ewa.client().start().value().seed) == SEED);
    CHECK_FALSE(game.map_seed().has_value());

    // Once it started, a map chosen changes nothing: no seed, no line.
    game.choose_library_map(wh::game::LibraryMap{.name = "Bridge", .seed = SEED}, hosting.ui);
    CHECK(game.map_name() == "Tech");
    CHECK_FALSE(game.map_seed().has_value());
    CHECK(logged(hosting.logs, "the game Ola's game plays on the library's Bridge") == 0);
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE(
    "the host's own map goes to every player as a map file, takes the ready flags back, and START gives it "
    "the rolling seed a new random map left, which the Map editor's map keeps",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game{wh::app::HostingOptions(options), THROUGH_WORMNAT2};
    constexpr std::uint32_t ROLLING_SEED = 0x1357'9BDF;
    const wh::assets::RandomMap made = wh::assets::random_map(0x0007'3039, false);
    // With no game, a map made goes nowhere.
    game.choose_own_map(own_file(made.header), ROLLING_SEED, hosting.ui);
    CHECK_FALSE(game.own_map().has_value());
    CHECK_FALSE(game.map_seed().has_value());
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    // The game opens on a map of the library, which is none of the host's
    // own.
    CHECK_FALSE(game.own_map().has_value());

    LobbyPlayer& ewa = hosting.join_locally("Ewa", options.game_at.port, std::nullopt);
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().bring_team(0, stored_team("Robaki")));
    REQUIRE(hosting.run(game, [&] { return ewa.client().can_press_ready(); }));
    game.press_ready(hosting.ui);
    REQUIRE(ewa.client().press_ready());
    REQUIRE(
        hosting.run(game, [&] { return ewa.client().own_ready() && ewa.client().rows()[0][lobby::row::READY] != 0; }));

    // Made, Ewa gets it as a map file of the generated type, with no name,
    // as WA.exe's host sends its preview's map; every ready flag goes back.
    // A random map's terrain has no version, so any logic version plays it.
    game.choose_own_map(own_file(made.header), made.rolling_seed, hosting.ui);
    CHECK(game.map_name().empty());
    CHECK(game.own_map() == own_file(made.header));
    CHECK(game.map_seed() == made.rolling_seed);
    const std::vector<std::uint8_t> file = wh::assets::write_generated_thm(made.header);
    REQUIRE(hosting.run(game, [&] { return ewa.client().map().file == file; }));
    CHECK(ewa.client().map().name.empty());
    CHECK_FALSE(ewa.client().own_ready());
    CHECK(ewa.client().rows()[0][lobby::row::READY] == 0);
    CHECK(logged(hosting.logs,
                 "the game Ola's game plays on the host's own map seeded with 471097, for logic "
                 "version -1 and up") == 1);

    // The Map editor's map, on the newest terrain, takes version 43 and up.
    // The editor leaves the rolling seed as it was: START still gives the
    // one the random map left.
    wh::assets::MapHeader edited = made.header;
    edited.terrain_word = wh::assets::pack_terrain({.index = 26, .version = 1});
    game.choose_own_map(own_file(edited), std::nullopt, hosting.ui);
    CHECK(game.own_map() == own_file(edited));
    CHECK(game.map_seed() == made.rolling_seed);
    REQUIRE(hosting.run(game, [&] { return ewa.client().map().file == wh::assets::write_generated_thm(edited); }));
    CHECK(logged(hosting.logs,
                 "the game Ola's game plays on the host's own map seeded with 471097, for logic "
                 "version 43 and up") == 1);

    // One the game's theme load would refuse isn't sent: the map stays.
    wh::assets::MapHeader refused = made.header;
    refused.reserved = 1;
    game.choose_own_map(own_file(refused), ROLLING_SEED, hosting.ui);
    CHECK(game.own_map() == own_file(edited));
    CHECK(game.map_seed() == made.rolling_seed);
    CHECK(logged(hosting.logs, spdlog::level::warn,
                 "the game Ola's game keeps its map: the host's own doesn't read as a map file") == 1);

    // A map of the library keeps the edited map as the last map file the
    // host made, as WA.exe's named pick leaves data\current.thm alone, so
    // the Map editor would still open on it.
    constexpr std::uint32_t LIBRARY_SEED = 0x2468'ACE0;
    game.choose_library_map(wh::game::LibraryMap{.name = "Bridge", .seed = LIBRARY_SEED}, hosting.ui);
    CHECK(game.map_name() == "Bridge");
    CHECK(game.map_seed() == LIBRARY_SEED);
    CHECK(game.own_map() == own_file(edited));
    REQUIRE(hosting.run(game, [&] { return ewa.client().map().name == "Bridge"; }));

    // A colour map's file goes as the host made it, in pieces past 5120
    // bytes, and is the host's own map.
    const wh::game::MapFile picture = picture_file(made.header);
    REQUIRE(picture.thm.size() > lobby::MAP_PIECE_SIZE);
    const auto picture_read = wh::assets::read_thm(picture.thm);
    REQUIRE(picture_read);
    game.choose_own_map(picture, std::nullopt, hosting.ui);
    CHECK(game.own_map() == picture);
    REQUIRE(hosting.run(game, [&] { return ewa.client().map().file == picture.thm; }));
    CHECK(logged(hosting.logs,
                 std::format("the game Ola's game plays on the host's own picture map, for logic version {} and up",
                             wh::assets::oldest_map_version(*picture_read))) == 1);

    // The random map again: START sends the rolling seed it left, whatever
    // the random bits.
    game.choose_own_map(own_file(made.header), made.rolling_seed, hosting.ui);
    CHECK(game.own_map() == own_file(made.header));
    REQUIRE(hosting.run(game, [&] { return ewa.client().map().file == file; }));
    game.press_ready(hosting.ui);
    REQUIRE(ewa.client().press_ready());
    REQUIRE(
        hosting.run(game, [&] { return ewa.client().own_ready() && ewa.client().rows()[0][lobby::row::READY] != 0; }));
    hosting.run_on(game);
    game.start({}, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return ewa.client().end() == lobby::End::STARTED; }));
    REQUIRE(ewa.client().start().has_value());
    CHECK(static_cast<std::uint32_t>(ewa.client().start().value().seed) == made.rolling_seed);

    // Once it started, a map made changes nothing.
    game.choose_own_map(own_file(edited), ROLLING_SEED, hosting.ui);
    CHECK(game.own_map() == own_file(made.header));
    CHECK_FALSE(game.map_seed().has_value());

    // A new game starts with no map file made.
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK_FALSE(game.own_map().has_value());
}

TEST_CASE(
    "between rounds the host's START starts the next round once everyone is back and ready, goes while too few sides "
    "are left for it, and goes back to the lobby once the match is over",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint32_t ROLLING_SEED = 77;
    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game{wh::app::HostingOptions(options), THROUGH_WORMNAT2};
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    LobbyPlayer& ewa = hosting.join_locally("Ewa", options.game_at.port, std::nullopt);
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().bring_team(0, stored_team("Robaki")));
    REQUIRE(hosting.run(game, [&] { return game.teams().size() == 1; }));
    // The host's own team, which plays on once Ewa has left.
    wh::assets::Team krety;
    krety.name = wh::assets::make_team_name("Krety");
    REQUIRE(game.bring_team(0, krety, hosting.ui).has_value());
    REQUIRE(hosting.run(game, [&] { return ewa.client().can_press_ready(); }));
    game.press_ready(hosting.ui);
    REQUIRE(ewa.client().press_ready());
    REQUIRE(
        hosting.run(game, [&] { return ewa.client().own_ready() && ewa.client().rows()[0][lobby::row::READY] != 0; }));
    game.start({}, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return game.round() != nullptr; }));
    CHECK_FALSE(game.round()->next_round);

    // The round won by the host's colour, the match going on: the end screen,
    // with the host's ready switch, and Back to the lobby under START.
    const wh::game::OnlineRoundEnd won{
        .over = {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true},
        .rolling_seed = ROLLING_SEED,
        .played = std::nullopt};
    CHECK_FALSE(game.round_played(won, hosting.ui).has_value());
    CHECK(game.round() == nullptr);
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(hosting.shows("lobby-ready"));
    CHECK(hosting.shows("lobby-start"));
    CHECK(hosting.shows("lobby-back"));
    // The teams are read only: a press on one does nothing.
    REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "team-0"));
    std::ignore = hosting.ui.take_actions();
    std::ignore = hosting.pressed(wh::ui::Key::RETURN);
    CHECK(hosting.ui.take_actions().empty());
    // Back to the lobby is off while Ewa isn't back.
    const auto back_sound = [&] {
        REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "lobby-back"));
        std::ignore = hosting.ui.take_sounds();
        std::ignore = hosting.pressed(wh::ui::Key::RETURN);
        std::ignore = hosting.ui.take_actions();
        return hosting.ui.take_sounds();
    };
    CHECK(back_sound() == std::vector<wh::ui::Sound>{wh::ui::Sound::REFUSED});

    // Ewa never comes back here: START and Back to the lobby wait for her.
    hosting.run_on(game);
    game.start({}, ANY_RANDOM, hosting.ui);
    game.back_to_lobby({}, ANY_RANDOM, hosting.ui);
    hosting.run_on(game);
    CHECK(game.round() == nullptr);
    CHECK(logged(hosting.logs, "the game Ola's game starts round 2") == 0);
    CHECK(logged(hosting.logs, "the game Ola's game goes back to the lobby") == 0);

    // Her connection gone, she counts as back and leaves. Teams of one
    // colour play as allies, and after a round of two sides the host's team
    // alone is too few for the next: START and the host's ready switch go,
    // and Back to the lobby takes the focus START had.
    REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "lobby-start"));
    ewa.leave();
    REQUIRE(hosting.run(game, [&] { return ewa.gone(); }));
    hosting.run_on(game);
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(hosting.shows("lobby-start"));
    CHECK_FALSE(hosting.shows("lobby-ready"));
    CHECK(wh::app::MenuScreen::focused(hosting.ui) == "lobby-back");
    game.start({}, ANY_RANDOM, hosting.ui);
    hosting.run_on(game);
    CHECK(game.round() == nullptr);
    CHECK(logged(hosting.logs, "the game Ola's game starts round 2") == 0);

    // Back to the lobby takes the host there, alone with its team. After the
    // first round of a match of one side, one is enough: START starts the
    // next round, with the seed the last one left.
    // The lobby's map gets a seed of its own again, which START sends.
    CHECK(back_sound() == std::vector<wh::ui::Sound>{wh::ui::Sound::CLICK});
    CHECK_FALSE(game.map_seed().has_value());
    constexpr std::uint32_t BACK_RANDOM = 55;
    game.back_to_lobby({}, BACK_RANDOM, hosting.ui);
    CHECK(logged(hosting.logs, "the game Ola's game goes back to the lobby") == 1);
    CHECK(game.map_seed() == BACK_RANDOM);
    game.start({}, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return game.round() != nullptr; }));
    CHECK_FALSE(game.round()->next_round);
    CHECK(game.round()->choices.seed == BACK_RANDOM);
    CHECK_FALSE(game.round_played(won, hosting.ui).has_value());
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(hosting.shows("lobby-start"));
    CHECK(hosting.shows("lobby-ready"));
    game.start({}, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return game.round() != nullptr; }));
    CHECK(logged(hosting.logs, "the game Ola's game starts round 2") == 1);
    CHECK(game.round()->next_round);
    CHECK(game.round()->choices.seed == ROLLING_SEED);

    // That round takes the match: START goes back to the lobby, whose ready
    // switch shows again.
    const wh::game::OnlineRoundEnd match_won{
        .over = {.end = lobby::RoundEnd::MATCH_OVER, .winner_alliance = 0, .counted = true},
        .rolling_seed = ROLLING_SEED,
        .played = std::nullopt};
    CHECK_FALSE(game.round_played(match_won, hosting.ui).has_value());
    CHECK(game.between_rounds());
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(hosting.shows("lobby-back"));
    CHECK_FALSE(hosting.shows("lobby-ready"));
    CHECK(hosting.shows("lobby-say"));
    game.start({}, ANY_RANDOM, hosting.ui);
    CHECK(logged(hosting.logs, "the game Ola's game goes back to the lobby") == 2);
    CHECK(game.round() == nullptr);
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(hosting.shows("lobby-ready"));
    CHECK_FALSE(hosting.shows("lobby-back"));
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("the end screen's Back to the lobby ends the match early, and START takes the focus it had", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game{wh::app::HostingOptions(options), THROUGH_WORMNAT2};
    // With no game, it does nothing, and no rounds are between.
    game.back_to_lobby({}, ANY_RANDOM, hosting.ui);
    CHECK_FALSE(game.between_rounds());
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    REQUIRE(hosting.run(game, [&] { return hosting.shows("lobby-ready"); }));
    // The host alone, with a team of its own, starts unready.
    wh::assets::Team robaki;
    robaki.name = wh::assets::make_team_name("Robaki");
    REQUIRE(game.bring_team(0, robaki, hosting.ui).has_value());
    // In the lobby, Back to the lobby does nothing.
    game.back_to_lobby({}, ANY_RANDOM, hosting.ui);
    CHECK(logged(hosting.logs, "the game Ola's game goes back to the lobby") == 0);
    CHECK_FALSE(game.between_rounds());
    game.start({}, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return game.round() != nullptr; }));
    CHECK(game.round()->links.empty());
    CHECK_FALSE(game.between_rounds());

    const wh::game::OnlineRoundEnd drawn{
        .over = {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false},
        .rolling_seed = 0,
        .played = std::nullopt};
    CHECK_FALSE(game.round_played(drawn, hosting.ui).has_value());
    CHECK(game.between_rounds());
    hosting.ui.update({.width = WIDE, .height = TALL});
    REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "lobby-back"));
    game.back_to_lobby({}, ANY_RANDOM, hosting.ui);
    CHECK(logged(hosting.logs, "the game Ola's game goes back to the lobby") == 1);
    CHECK_FALSE(game.between_rounds());
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(wh::app::MenuScreen::focused(hosting.ui) == "lobby-start");
    CHECK(hosting.shows("lobby-ready"));
    // Back in the lobby, the game starts its match again from its first
    // round.
    game.start({}, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return game.round() != nullptr; }));
    CHECK_FALSE(game.round()->next_round);
    CHECK(logged(hosting.logs, "the game Ola's game starts") == 2);

    // Back to the lobby from anywhere else on the end screen leaves the
    // focus where it was.
    CHECK_FALSE(game.round_played(drawn, hosting.ui).has_value());
    hosting.ui.update({.width = WIDE, .height = TALL});
    REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "match-scheme"));
    game.back_to_lobby({}, ANY_RANDOM, hosting.ui);
    CHECK(logged(hosting.logs, "the game Ola's game goes back to the lobby") == 2);
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(wh::app::MenuScreen::focused(hosting.ui) == "match-scheme");
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("Say keeps a line half typed while the lobby page shows again, and the next game hosted starts it empty",
          "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    HostGame game{hosting.local_options(), THROUGH_WORMNAT2};
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    wh::app::MenuScreen menu = hosting.lobby_page();
    // The lobby page shown anew, as another tab is left for the Game tab:
    // what Enter in Say sends from there.
    const auto sent_from_say = [&] {
        std::ignore = hosting.frame(game);
        for (const std::string_view tab : {"tab:settings", "tab:game"}) {
            CHECK(menu.apply_action(tab, hosting.ui) == wh::app::ScreenRequest::NONE);
        }

        REQUIRE(menu.page() == wh::menu::MenuPage::LOBBY);
        hosting.ui.update({.width = WIDE, .height = TALL});
        REQUIRE(wh::app::MenuScreen::focus(hosting.ui, wh::app::SAY_ID));
        std::ignore = hosting.ui.take_actions();
        std::ignore = hosting.ui.apply(wh::ui::KeyChanged{.key = wh::ui::Key::RETURN, .down = true});
        std::ignore = hosting.ui.apply(wh::ui::KeyChanged{.key = wh::ui::Key::RETURN, .down = false});
        return hosting.ui.take_actions();
    };

    game.type_line("half typ");
    CHECK(sent_from_say() == std::vector<std::string>{"lobby:send:half typ"});
    // Once sent, Say is empty.
    game.say_line("half typ", hosting.ui);
    CHECK(sent_from_say().empty());
    // The next game hosted starts with Say empty too.
    game.type_line("for the last game");
    std::ignore = hosting.frame(game);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK(sent_from_say().empty());
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("the lobby says where players find a game on the local network, and a room's", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Hosting hosting;
    SECTION("on the local network") {
        HostGame game(hosting.local_options(), THROUGH_WORMNAT2);
        game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
        game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
        std::ignore = hosting.frame(game);
        const wh::app::MenuScreen menu = hosting.lobby_page();
        CHECK(hosting.shows("lobby-local-help"));
        CHECK_FALSE(hosting.shows("lobby-wormnet-help"));
    }

    SECTION("in a room") {
        wh::app::HostingOptions options = hosting.options();
        options.country = "PL";
        HostGame game(std::move(options), THROUGH_WORMNAT2);
        game.choose_place(IN_ROOM, "Ola", hosting.ui);
        game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
        REQUIRE(hosting.run(game,
                            [&] { return logged(hosting.logs, "the game Ola's game is open in #AnythingGoes") == 1; }));
        CHECK(hosting.wormnet.game_asked.front().ends_with("&Loc=37&Type=1686588496"));
        const wh::app::MenuScreen menu = hosting.lobby_page();
        CHECK(hosting.shows("lobby-wormnet-help"));
        CHECK_FALSE(hosting.shows("lobby-local-help"));
    }

    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("the host changes the lobby's scheme, quick options and edited scheme, sending each to joined players",
          "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::game::MatchScheme;
    using wh::game::UserScheme;
    using wh::match_setup::QuickOption;
    using wh::match_setup::SchemeRule;
    using wh::match_setup::StepEnds;
    using wh::match_setup::StepWay;

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game{wh::app::HostingOptions(options), THROUGH_WORMNAT2};

    // With no game open, stepping or setting does nothing.
    CHECK(game.step_scheme(hosting.builtins, StepWay::UP, {}, hosting.ui).empty());
    game.step_quick_option(QuickOption::TURN_TIME, StepWay::UP, hosting.ui);
    game.set_scheme(MatchScheme(hosting.builtins), hosting.ui);

    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    LobbyPlayer& ewa = hosting.join_locally("Ewa", options.game_at.port, std::nullopt);
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().step() == lobby::Step::LOBBY);
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(hosting.shows("match-weapons"));
    CHECK(hosting.shows("match-rules"));

    REQUIRE(ewa.client().bring_team(0, stored_team("Robaki")));
    REQUIRE(hosting.run(game, [&] { return ewa.client().can_press_ready(); }));

    // Ready both sides so we can verify scheme changes clear ready flags on
    // the host side (as WA.exe's host does without sending READY back).
    game.press_ready(hosting.ui);
    REQUIRE(ewa.client().press_ready());
    REQUIRE(
        hosting.run(game, [&] { return ewa.client().own_ready() && ewa.client().rows()[0][lobby::row::READY] != 0; }));

    // 1. Stepping to the next built-in scheme sends BUILTIN_SCHEME and clears
    // ready flags on the host side.
    const std::int32_t initial_builtin = game.scheme().builtin();
    CHECK(game.step_scheme(hosting.builtins, StepWay::UP, {}, hosting.ui).empty());
    CHECK(game.scheme().builtin() != initial_builtin);
    REQUIRE(hosting.run(game, [&] {
        return ewa.client().scheme_builtin() == game.scheme().builtin() && !ewa.client().scheme_modified();
    }));

    // START refuses because the scheme change cleared both ready flags on the
    // host side (and pressing ready toggles the host back ON, not off).
    game.start({}, ANY_RANDOM, hosting.ui);
    hosting.run_on(game);
    CHECK(ewa.client().end() == lobby::End::NONE);

    // 2. Stepping a quick option sends the option byte and marks modified.
    const std::uint8_t turn_before = game.scheme().quick_option(QuickOption::TURN_TIME);
    game.step_quick_option(QuickOption::TURN_TIME, StepWay::UP, hosting.ui);
    const std::uint8_t turn_after = game.scheme().quick_option(QuickOption::TURN_TIME);
    CHECK(turn_after != turn_before);
    REQUIRE(hosting.run(game, [&] {
        return ewa.client().scheme_modified() &&
               ewa.client().scheme().at(static_cast<std::size_t>(wh::assets::SchemeOption::TURN_TIME)) == turn_after;
    }));

    // Step each of the remaining five quick options and check the joined player sees all of them.
    for (const QuickOption option : {QuickOption::ROUND_TIME, QuickOption::WINS, QuickOption::WORM_SELECT,
                                     QuickOption::WORM_ENERGY, QuickOption::PLACING_WORMS}) {
        const std::uint8_t before = game.scheme().quick_option(option);
        game.step_quick_option(option, StepWay::UP, hosting.ui);
        const std::uint8_t after = game.scheme().quick_option(option);
        CHECK(after != before);
        const auto offset = static_cast<std::size_t>(wh::match_setup::scheme_option(option));
        REQUIRE(hosting.run(game, [&] { return ewa.client().scheme().at(offset) == after; }));
    }

    // 3. Stepping into a user scheme file (skipping an unreadable one) sends SCHEME,
    // keeps the file's name on the host and reports the skipped file.
    MatchScheme custom_file(hosting.builtins);
    custom_file.step_rule(SchemeRule::RETREAT_TIME, StepWay::UP, StepEnds::WRAP);
    const std::vector<UserScheme> files{
        {.file = "Broken", .scheme = std::unexpected(std::string("bad scheme"))},
        {.file = "MyLeague", .scheme = MatchScheme::from_file("MyLeague", custom_file.bytes())},
    };
    std::vector<std::string> passed;
    for (std::size_t tries = 0; tries < 20 && game.scheme().name() != "MyLeague"; ++tries) {
        for (std::string& skipped : game.step_scheme(hosting.builtins, StepWay::UP, files, hosting.ui)) {
            passed.push_back(std::move(skipped));
        }
    }
    CHECK(game.scheme().name() == "MyLeague");
    CHECK(passed == std::vector<std::string>{"Broken"});
    REQUIRE(hosting.run(game, [&] {
        return ewa.client().scheme_builtin() == MatchScheme::CUSTOM &&
               std::ranges::equal(ewa.client().scheme(), custom_file.bytes());
    }));

    // Stepping a quick option on a user scheme file drops the file's name to
    // "[ User defined ]" on the host and sends the updated option byte.
    const std::uint8_t file_turn_before = game.scheme().quick_option(QuickOption::TURN_TIME);
    game.step_quick_option(QuickOption::TURN_TIME, StepWay::UP, hosting.ui);
    const std::uint8_t file_turn_after = game.scheme().quick_option(QuickOption::TURN_TIME);
    CHECK(file_turn_after != file_turn_before);
    CHECK(game.scheme().name() == "[ User defined ]");
    REQUIRE(hosting.run(game, [&] {
        return ewa.client().scheme().at(static_cast<std::size_t>(wh::assets::SchemeOption::TURN_TIME)) ==
               file_turn_after;
    }));

    // 4. Editing via set_scheme (Weapons / All rules) sends the full scheme.
    MatchScheme edited = game.scheme();
    edited.step_rule(SchemeRule::HEALTH_CRATE_ENERGY, StepWay::UP, StepEnds::WRAP);
    game.set_scheme(edited, hosting.ui);
    CHECK(game.scheme() == edited);
    REQUIRE(hosting.run(game, [&] { return std::ranges::equal(ewa.client().scheme(), edited.bytes()); }));

    // 5. Once both ready again and the game starts, stepping or setting changes nothing.
    game.press_ready(hosting.ui);
    REQUIRE(ewa.client().press_ready());
    REQUIRE(hosting.run(game, [&] { return !ewa.client().own_ready(); }));
    REQUIRE(ewa.client().press_ready());
    REQUIRE(hosting.run(game, [&] { return ewa.client().own_ready(); }));
    hosting.run_on(game);
    game.start({}, ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return ewa.client().end() == lobby::End::STARTED; }));
    CHECK(game.step_scheme(hosting.builtins, StepWay::UP, files, hosting.ui).empty());
    game.step_quick_option(QuickOption::TURN_TIME, StepWay::UP, hosting.ui);
    game.set_scheme(MatchScheme(hosting.builtins), hosting.ui);
    CHECK(game.scheme() == edited);

    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("HostGame clears unapplied WORMHEAD rules when stepping onto a saved .wscx scheme in a lobby", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::assets::WormheadRules;
    using wh::assets::WormheadTurnMode;
    using wh::game::MatchScheme;
    using wh::game::UserScheme;
    using wh::match_setup::StepWay;

    Hosting hosting;
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game(wh::app::HostingOptions{options}, THROUGH_WORMNAT2);
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.open("Ola", wh::assets::test::builtin_schemes_folder(), hosting.builtins, ANY_RANDOM, hosting.ui);
    CHECK_FALSE(game.wormhead_lobby());
    const wh::app::MenuScreen menu = hosting.lobby_page();
    LobbyPlayer& ewa = hosting.join_locally("Ewa", options.game_at.port, std::nullopt);
    REQUIRE(hosting.settle(game, ewa));
    REQUIRE(ewa.client().step() == lobby::Step::LOBBY);

    MatchScheme simultaneous(hosting.builtins);
    const WormheadRules rules{.turn_mode = WormheadTurnMode::SIMULTANEOUS};
    const std::vector<UserScheme> files{
        {.file = "MySim", .scheme = MatchScheme::from_file("MySim", simultaneous.bytes(), rules)},
    };
    for (std::size_t tries = 0; tries < 20 && game.scheme().name() != "MySim"; ++tries) {
        CHECK(game.step_scheme(hosting.builtins, StepWay::UP, files, hosting.ui).empty());
    }

    REQUIRE(game.scheme().name() == "MySim");
    CHECK(game.scheme().file() == "MySim");
    CHECK_FALSE(game.scheme().has_wormhead_rules());
    CHECK(game.scheme().wormhead_rules().turn_mode == WormheadTurnMode::SEQUENTIAL);

    const auto notice = game.take_scheme_notice();
    CHECK(notice == Toast::Words{.heading = "WORMHEAD rules aren't used",
                                 .name = "MySim",
                                 .reason = "This lobby uses only the scheme's WA rules for now."});
    CHECK_FALSE(game.take_scheme_notice().has_value());
    CHECK(logged(hosting.logs, spdlog::level::warn,
                 "the game Ola's game ignores WORMHEAD rules from the scheme MySim") == 1);
    REQUIRE(hosting.run(game, [&] {
        return ewa.client().scheme_builtin() == MatchScheme::CUSTOM &&
               std::ranges::equal(ewa.client().scheme(), simultaneous.bytes());
    }));

    // Stepping off clears the notice and leaves WA built-in schemes clean.
    CHECK(game.step_scheme(hosting.builtins, StepWay::UP, files, hosting.ui).empty());
    CHECK_FALSE(game.take_scheme_notice().has_value());
    CHECK_FALSE(game.scheme().has_wormhead_rules());
}

TEST_CASE(
    "HostGame switches between WA compatibility and WORMHEAD rules, and JoinedGame receives simultaneous turns "
    "with settle",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::assets::WormheadTurnMode;
    using wh::wormnet::ListedGame;

    Hosting hosting;
    const wh::match_setup::test::SyntheticGame match_game;
    wh::testing::install_match_files(match_game);
    const wh::assets::BuiltinSchemes folder_builtins = wh::testing::folder_builtin_schemes(match_game.folder().root());
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game(wh::app::HostingOptions{options}, THROUGH_WORMNAT2);
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    const wh::app::MenuScreen menu = hosting.host_game_page();

    const auto apply_host_actions = [&] {
        for (const std::string& action : hosting.ui.take_actions()) {
            if (const auto rules = wh::app::host_rules_chosen(action)) {
                game.choose_rules(*rules, hosting.ui);
            }
        }
        hosting.ui.update({.width = WIDE, .height = TALL});
    };

    const auto team = [](std::string_view name) {
        wh::assets::Team saved;
        saved.name = wh::assets::make_team_name(name);
        return saved;
    };

    const auto open_and_start = [&](std::string_view name) {
        game.type_name(name);
        game.open("Ola", match_game.folder().root(), folder_builtins, ANY_RANDOM, hosting.ui);
        REQUIRE(game.opened());
        wh::testing::install_library_map(match_game, game.map_name());
        wh::app::JoinedGame joined;
        const ListedGame listed{.name = std::string(name),
                                .host = "Ola",
                                .channel = "",
                                .topic = "",
                                .country = "",
                                .password = false,
                                .local_network = true,
                                .address = "127.0.0.1",
                                .port = options.game_at.port,
                                .id = 0};
        REQUIRE_FALSE(joined.join(listed, "Ewa", folder_builtins, ANY_RANDOM, hosting.ui));
        const auto tick = [&] {
            std::ignore = hosting.frame(game);
            return joined.follow(hosting.ui, true, hosting.now_ms);
        };
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            return game.removable_players().size() == 1 &&
                   logged(hosting.logs, std::format("in the game {} of Ola", name)) == 1;
        }));
        REQUIRE(game.bring_team(0, team("Robaki"), hosting.ui).has_value());
        REQUIRE(joined.bring_team(0, team("Krety"), hosting.ui).has_value());
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            return game.teams().size() == 2 && joined.teams().size() == 2;
        }));
        game.press_ready(hosting.ui);
        joined.press_ready(hosting.ui);
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            if (game.round() == nullptr) {
                game.start({}, ANY_RANDOM, hosting.ui);
            }
            return game.round() != nullptr && joined.round() != nullptr;
        }));
        const auto* const host_round = game.round();
        const auto* const joined_round = joined.round();
        REQUIRE(host_round != nullptr);
        REQUIRE(joined_round != nullptr);
        if (host_round == nullptr || joined_round == nullptr) {
            return std::vector<std::uint8_t>{};
        }
        const std::vector<std::uint8_t> rules = joined_round->choices.wormhead_rules;
        {
            const auto host_match = wh::game::Match::start_online({.choices = host_round->choices,
                                                                   .links = host_round->links,
                                                                   .before = std::nullopt,
                                                                   .rounds_before = host_round->rounds_before},
                                                                  match_game.folder().root(), folder_builtins,
                                                                  wh::controls::default_bindings());
            const auto client_match = wh::game::Match::start_online({.choices = joined_round->choices,
                                                                     .links = joined_round->links,
                                                                     .before = std::nullopt,
                                                                     .rounds_before = joined_round->rounds_before},
                                                                    match_game.folder().root(), folder_builtins,
                                                                    wh::controls::default_bindings());
            REQUIRE(host_match.has_value());
            REQUIRE(client_match.has_value());
            CHECK_FALSE(host_match.value().simultaneous());
            CHECK_FALSE(client_match.value().simultaneous());
        }
        std::ignore = game.round_played({}, hosting.ui);
        std::ignore = joined.round_played({}, hosting.ui);
        REQUIRE(wh::test::until([&] {
            std::ignore = hosting.frame(game);
            std::ignore = joined.follow(hosting.ui, false, hosting.now_ms);
            return !joined.connected();
        }));
        return rules;
    };

    // 1. Default is WA compatibility: empty rules block on the wire.
    const std::vector<std::uint8_t> wa_default = open_and_start("WA default");
    CHECK(wa_default.empty());
    CHECK(wh::match_setup::plays_wormhead_rules(wa_default));
    const auto parsed_wa = wh::match_setup::wormhead_rules_for_match(wa_default);
    REQUIRE(parsed_wa.has_value());
    CHECK_FALSE(parsed_wa->has_value());

    // 2. Switching to WORMHEAD rules through the menu action greets joining
    // clients with the default WORMHEAD rule block (version header alone).
    REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "host-rules"));
    std::ignore = hosting.ui.take_actions();
    CHECK(hosting.pressed(wh::ui::Key::RIGHT) == "host-rules");
    apply_host_actions();
    const std::vector<std::uint8_t> wormhead = open_and_start("WORMHEAD rules");
    CHECK(wormhead == std::vector<std::uint8_t>{wh::assets::WORMHEAD_RULES_VERSION});
    CHECK(wh::match_setup::plays_wormhead_rules(wormhead));
    const auto parsed_wormhead = wh::match_setup::wormhead_rules_for_match(wormhead);
    REQUIRE(parsed_wormhead.has_value());
    CHECK_FALSE(parsed_wormhead->has_value());

    // 3. Switching back to WA compatibility clears the rules block again.
    REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "host-rules"));
    std::ignore = hosting.ui.take_actions();
    CHECK(hosting.pressed(wh::ui::Key::LEFT) == "host-rules");
    apply_host_actions();
    const std::vector<std::uint8_t> wa_again = open_and_start("WA again");
    CHECK(wa_again.empty());

    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE(
    "WORMHEAD lobby Turn mode edit broadcasts WORMHEAD_RULES, requires acks before starting, and launches a "
    "Simultaneous match",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::assets::WormheadTurnMode;
    using wh::wormnet::ListedGame;

    Hosting hosting;
    const wh::match_setup::test::SyntheticGame match_game;
    wh::testing::install_match_files(match_game);
    const wh::assets::BuiltinSchemes folder_builtins = wh::testing::folder_builtin_schemes(match_game.folder().root());
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game(wh::app::HostingOptions{options}, THROUGH_WORMNAT2);
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.choose_rules(true, hosting.ui);
    wh::app::MenuScreen menu = hosting.lobby_page();
    game.type_name("Sim edit");
    game.open("Ola", match_game.folder().root(), folder_builtins, ANY_RANDOM, hosting.ui);
    REQUIRE(game.opened());
    CHECK(game.wormhead_lobby());
    wh::testing::install_library_map(match_game, game.map_name());

    const auto team = [](std::string_view name) {
        wh::assets::Team saved;
        saved.name = wh::assets::make_team_name(name);
        return saved;
    };

    wh::app::JoinedGame joined;
    const ListedGame listed{.name = "Sim edit",
                            .host = "Ola",
                            .channel = "",
                            .topic = "",
                            .country = "",
                            .password = false,
                            .local_network = true,
                            .address = "127.0.0.1",
                            .port = options.game_at.port,
                            .id = 0};
    REQUIRE_FALSE(joined.join(listed, "Ewa", folder_builtins, ANY_RANDOM, hosting.ui));
    const auto tick = [&] {
        std::ignore = hosting.frame(game);
        return joined.follow(hosting.ui, true, hosting.now_ms);
    };
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        return game.removable_players().size() == 1 && logged(hosting.logs, "in the game Sim edit of Ola") == 1;
    }));
    REQUIRE(game.bring_team(0, team("Robaki"), hosting.ui).has_value());
    REQUIRE(joined.bring_team(0, team("Krety"), hosting.ui).has_value());
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        return game.teams().size() == 2 && joined.teams().size() == 2;
    }));
    const auto scheme_builtin_on_client = [&](std::int32_t expected) {
        const auto scheme = joined.scheme();
        return scheme.has_value() && scheme->builtin == expected;
    };

    game.press_ready(hosting.ui);
    joined.press_ready(hosting.ui);
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        return joined.own_ready();
    }));

    // Open Scheme -> WORMHEAD tab over the lobby and switch Turn mode to
    // Simultaneous.
    menu.follow_lobby_wormhead(game.wormhead_lobby(), hosting.ui);
    menu.follow_lobby_scheme(game.scheme(), hosting.ui);
    CHECK(menu.apply_action("match:rules", hosting.ui) == wh::app::ScreenRequest::NONE);
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(menu.apply_input(wh::ui::KeyChanged{.key = wh::ui::Key::Q, .down = true}, hosting.ui));
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(wh::app::MenuScreen::focused(hosting.ui) == "wormhead-turn-mode");
    CHECK(menu.apply_action("wormhead:turn-mode:up", hosting.ui) == wh::app::ScreenRequest::CHANGE_LOBBY_SCHEME);
    game.set_scheme(menu.lobby_scheme(), hosting.ui);
    CHECK_FALSE(game.take_scheme_notice().has_value());
    menu.follow_lobby_scheme(game.scheme(), hosting.ui);
    CHECK(game.scheme().wormhead_rules().turn_mode == WormheadTurnMode::SIMULTANEOUS);

    // Before the client acknowledges WORMHEAD_RULES, START is refused even if
    // the host readies up and tries to start immediately.
    game.press_ready(hosting.ui);
    game.start({}, ANY_RANDOM, hosting.ui);
    CHECK(game.round() == nullptr);

    // Return to the lobby and wait until JoinedGame processes WORMHEAD_RULES
    // (clearing its readiness and queuing WORMHEAD_RULES_ANSWER on the FIFO
    // TCP stream ahead of the next READY). Start stays blocked until the
    // client readies up again (the host is already ready from above).
    CHECK(menu.apply_input(wh::ui::KeyChanged{.key = wh::ui::Key::ESCAPE, .down = true}, hosting.ui));
    hosting.ui.update({.width = WIDE, .height = TALL});
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        return !joined.own_ready() && scheme_builtin_on_client(wh::game::MatchScheme::CUSTOM);
    }));
    game.start({}, ANY_RANDOM, hosting.ui);
    CHECK(game.round() == nullptr);
    joined.press_ready(hosting.ui);
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        if (game.round() == nullptr) {
            game.start({}, ANY_RANDOM, hosting.ui);
        }
        return game.round() != nullptr && joined.round() != nullptr;
    }));
    const auto* const host_round = game.round();
    const auto* const joined_round = joined.round();
    REQUIRE(host_round != nullptr);
    REQUIRE(joined_round != nullptr);
    {
        const auto host_match = wh::game::Match::start_online({.choices = host_round->choices,
                                                               .links = host_round->links,
                                                               .before = std::nullopt,
                                                               .rounds_before = host_round->rounds_before},
                                                              match_game.folder().root(), folder_builtins,
                                                              wh::controls::default_bindings());
        const auto client_match = wh::game::Match::start_online({.choices = joined_round->choices,
                                                                 .links = joined_round->links,
                                                                 .before = std::nullopt,
                                                                 .rounds_before = joined_round->rounds_before},
                                                                match_game.folder().root(), folder_builtins,
                                                                wh::controls::default_bindings());
        REQUIRE(host_match.has_value());
        REQUIRE(client_match.has_value());
        CHECK(host_match.value().simultaneous());
        CHECK(client_match.value().simultaneous());
    }
    std::ignore = game.round_played({}, hosting.ui);
    std::ignore = joined.round_played({}, hosting.ui);
    REQUIRE(wh::test::until([&] {
        std::ignore = hosting.frame(game);
        std::ignore = joined.follow(hosting.ui, false, hosting.now_ms);
        return !joined.connected();
    }));
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE(
    "WORMHEAD lobby steps onto .wscx schemes, guards unplayable rules, and resets to Sequential on built-in schemes",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::assets::WormheadGameMode;
    using wh::assets::WormheadRules;
    using wh::assets::WormheadTurnMode;
    using wh::game::MatchScheme;
    using wh::game::UserScheme;
    using wh::match_setup::StepWay;
    using wh::wormnet::ListedGame;

    Hosting hosting;
    const wh::match_setup::test::SyntheticGame match_game;
    wh::testing::install_match_files(match_game);
    const wh::assets::BuiltinSchemes folder_builtins = wh::testing::folder_builtin_schemes(match_game.folder().root());
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game(wh::app::HostingOptions{options}, THROUGH_WORMNAT2);
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.choose_rules(true, hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();

    const auto team = [](std::string_view name) {
        wh::assets::Team saved;
        saved.name = wh::assets::make_team_name(name);
        return saved;
    };

    const MatchScheme base(folder_builtins);
    const WormheadRules sim_rules{.turn_mode = WormheadTurnMode::SIMULTANEOUS};
    const WormheadRules fog_rules{.game_mode = WormheadGameMode::RACE,
                                  .fog_of_war = wh::assets::WormheadFogOfWarRule{}};
    const std::vector<UserScheme> files{
        {.file = "MySim", .scheme = MatchScheme::from_file("MySim", base.bytes(), sim_rules)},
        {.file = "FullRules", .scheme = MatchScheme::from_file("FullRules", base.bytes(), fog_rules)},
    };

    const auto run_picker_match = [&](std::string_view name, bool pick_sim, bool expected_simultaneous) {
        game.type_name(name);
        game.open("Ola", match_game.folder().root(), folder_builtins, ANY_RANDOM, hosting.ui);
        REQUIRE(game.opened());
        REQUIRE(game.wormhead_lobby());
        wh::testing::install_library_map(match_game, game.map_name());

        wh::app::JoinedGame joined;
        const ListedGame listed{.name = std::string(name),
                                .host = "Ola",
                                .channel = "",
                                .topic = "",
                                .country = "",
                                .password = false,
                                .local_network = true,
                                .address = "127.0.0.1",
                                .port = options.game_at.port,
                                .id = 0};
        REQUIRE_FALSE(joined.join(listed, "Ewa", folder_builtins, ANY_RANDOM, hosting.ui));
        const auto tick = [&] {
            std::ignore = hosting.frame(game);
            return joined.follow(hosting.ui, true, hosting.now_ms);
        };
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            return game.removable_players().size() == 1 &&
                   logged(hosting.logs, std::format("in the game {} of Ola", name)) == 1;
        }));
        REQUIRE(game.bring_team(0, team("Robaki"), hosting.ui).has_value());
        REQUIRE(joined.bring_team(0, team("Krety"), hosting.ui).has_value());
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            return game.teams().size() == 2 && joined.teams().size() == 2;
        }));

        const auto scheme_builtin_on_client = [&](std::int32_t expected) {
            const auto scheme = joined.scheme();
            return scheme.has_value() && scheme->builtin == expected;
        };

        // Ready both players first so waiting for client readiness to clear
        // deterministically confirms WORMHEAD_RULES was processed and acked.
        game.press_ready(hosting.ui);
        joined.press_ready(hosting.ui);
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            return joined.own_ready();
        }));

        // Step to MySim.
        for (std::size_t tries = 0; tries < 20 && game.scheme().name() != "MySim"; ++tries) {
            CHECK(game.step_scheme(folder_builtins, StepWay::UP, files, hosting.ui).empty());
        }
        REQUIRE(game.scheme().name() == "MySim");
        CHECK_FALSE(game.take_scheme_notice().has_value());
        CHECK(game.scheme().wormhead_rules().turn_mode == WormheadTurnMode::SIMULTANEOUS);

        // Stepping onto FullRules keeps MySim's playable rules and surfaces a notice.
        CHECK(game.step_scheme(folder_builtins, StepWay::UP, files, hosting.ui).empty());
        CHECK(game.scheme().name() == "FullRules");
        CHECK(game.scheme().wormhead_rules().turn_mode == WormheadTurnMode::SIMULTANEOUS);
        CHECK(game.scheme().wormhead_rules().game_mode == WormheadGameMode::STANDARD);
        CHECK_FALSE(game.scheme().wormhead_rules().fog_of_war.has_value());
        const auto step_notice = game.take_scheme_notice();
        REQUIRE(step_notice.has_value());
        CHECK(step_notice->heading == "WORMHEAD rules aren't playable yet");
        CHECK(step_notice->name == "FullRules");

        // Directly setting an unplayable rule leaves the lobby's active scheme untouched.
        MatchScheme edited = game.scheme();
        edited.set_wormhead_rules(fog_rules);
        game.set_scheme(edited, hosting.ui);
        const auto edit_notice = game.take_scheme_notice();
        REQUIRE(edit_notice.has_value());
        CHECK(edit_notice->heading == "WORMHEAD rules aren't playable yet");
        CHECK(game.scheme().name() == "FullRules");
        CHECK(game.scheme().wormhead_rules().turn_mode == WormheadTurnMode::SIMULTANEOUS);

        if (pick_sim) {
            CHECK(game.step_scheme(folder_builtins, StepWay::DOWN, files, hosting.ui).empty());
            REQUIRE(game.scheme().name() == "MySim");
            CHECK_FALSE(game.take_scheme_notice().has_value());
        } else {
            // Stepping past FullRules reaches built-in Beginner and resets rules to Sequential.
            CHECK(game.step_scheme(folder_builtins, StepWay::UP, files, hosting.ui).empty());
            REQUIRE(game.scheme().name() == "Beginner");
            CHECK_FALSE(game.take_scheme_notice().has_value());
            CHECK(game.scheme().wormhead_rules() == WormheadRules{});
        }

        const std::int32_t expected_builtin = pick_sim ? MatchScheme::CUSTOM : 1;
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            return !joined.own_ready() && scheme_builtin_on_client(expected_builtin);
        }));
        CHECK(joined.joined());
        game.press_ready(hosting.ui);
        joined.press_ready(hosting.ui);
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            if (game.round() == nullptr) {
                game.start({}, ANY_RANDOM, hosting.ui);
            }
            return game.round() != nullptr && joined.round() != nullptr;
        }));
        const auto* const host_round = game.round();
        const auto* const joined_round = joined.round();
        REQUIRE(host_round != nullptr);
        REQUIRE(joined_round != nullptr);
        {
            const auto host_match = wh::game::Match::start_online({.choices = host_round->choices,
                                                                   .links = host_round->links,
                                                                   .before = std::nullopt,
                                                                   .rounds_before = host_round->rounds_before},
                                                                  match_game.folder().root(), folder_builtins,
                                                                  wh::controls::default_bindings());
            const auto client_match = wh::game::Match::start_online({.choices = joined_round->choices,
                                                                     .links = joined_round->links,
                                                                     .before = std::nullopt,
                                                                     .rounds_before = joined_round->rounds_before},
                                                                    match_game.folder().root(), folder_builtins,
                                                                    wh::controls::default_bindings());
            REQUIRE(host_match.has_value());
            REQUIRE(client_match.has_value());
            CHECK(host_match.value().simultaneous() == expected_simultaneous);
            CHECK(client_match.value().simultaneous() == expected_simultaneous);
        }
        std::ignore = game.round_played({}, hosting.ui);
        std::ignore = joined.round_played({}, hosting.ui);
        REQUIRE(wh::test::until([&] {
            std::ignore = hosting.frame(game);
            std::ignore = joined.follow(hosting.ui, false, hosting.now_ms);
            return !joined.connected();
        }));
    };

    run_picker_match("Pick Sim", true, true);
    run_picker_match("Pick Builtin", false, false);
    CHECK(logged(hosting.logs, spdlog::level::warn,
                 "the game Pick Sim keeps its previous WORMHEAD rules: FullRules can't be played online yet") == 1);
    CHECK(logged(hosting.logs, spdlog::level::warn,
                 "the game Pick Sim keeps its previous WORMHEAD rules: [ User defined ] can't be played online yet") ==
          1);
}

TEST_CASE("WA compatibility lobby isolates saved .wscx Simultaneous schemes and starts sequentially", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::assets::WormheadRules;
    using wh::assets::WormheadTurnMode;
    using wh::game::MatchScheme;
    using wh::game::UserScheme;
    using wh::match_setup::StepWay;
    using wh::wormnet::ListedGame;

    Hosting hosting;
    const wh::match_setup::test::SyntheticGame match_game;
    wh::testing::install_match_files(match_game);
    const wh::assets::BuiltinSchemes folder_builtins = wh::testing::folder_builtin_schemes(match_game.folder().root());
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game(wh::app::HostingOptions{options}, THROUGH_WORMNAT2);
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    game.type_name("WA isolation");
    game.open("Ola", match_game.folder().root(), folder_builtins, ANY_RANDOM, hosting.ui);
    REQUIRE(game.opened());
    CHECK_FALSE(game.wormhead_lobby());
    wh::testing::install_library_map(match_game, game.map_name());

    const auto team = [](std::string_view name) {
        wh::assets::Team saved;
        saved.name = wh::assets::make_team_name(name);
        return saved;
    };

    wh::app::JoinedGame joined;
    const ListedGame listed{.name = "WA isolation",
                            .host = "Ola",
                            .channel = "",
                            .topic = "",
                            .country = "",
                            .password = false,
                            .local_network = true,
                            .address = "127.0.0.1",
                            .port = options.game_at.port,
                            .id = 0};
    REQUIRE_FALSE(joined.join(listed, "Ewa", folder_builtins, ANY_RANDOM, hosting.ui));
    const auto tick = [&] {
        std::ignore = hosting.frame(game);
        return joined.follow(hosting.ui, true, hosting.now_ms);
    };
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        return game.removable_players().size() == 1 && logged(hosting.logs, "in the game WA isolation of Ola") == 1;
    }));
    REQUIRE(game.bring_team(0, team("Robaki"), hosting.ui).has_value());
    REQUIRE(joined.bring_team(0, team("Krety"), hosting.ui).has_value());
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        return game.teams().size() == 2 && joined.teams().size() == 2;
    }));

    const MatchScheme base(folder_builtins);
    const WormheadRules sim_rules{.turn_mode = WormheadTurnMode::SIMULTANEOUS};
    const std::vector<UserScheme> files{
        {.file = "MySim", .scheme = MatchScheme::from_file("MySim", base.bytes(), sim_rules)},
    };
    for (std::size_t tries = 0; tries < 20 && game.scheme().name() != "MySim"; ++tries) {
        CHECK(game.step_scheme(folder_builtins, StepWay::UP, files, hosting.ui).empty());
    }
    REQUIRE(game.scheme().name() == "MySim");
    CHECK_FALSE(game.scheme().has_wormhead_rules());
    const auto notice = game.take_scheme_notice();
    CHECK(notice == Toast::Words{.heading = "WORMHEAD rules aren't used",
                                 .name = "MySim",
                                 .reason = "This lobby uses only the scheme's WA rules for now."});

    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        const auto scheme = joined.scheme();
        return scheme.has_value() && scheme->builtin == MatchScheme::CUSTOM &&
               std::ranges::equal(scheme->body, base.bytes());
    }));
    game.press_ready(hosting.ui);
    joined.press_ready(hosting.ui);
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        if (game.round() == nullptr) {
            game.start({}, ANY_RANDOM, hosting.ui);
        }
        return game.round() != nullptr && joined.round() != nullptr;
    }));
    const auto* const host_round = game.round();
    const auto* const joined_round = joined.round();
    REQUIRE(host_round != nullptr);
    REQUIRE(joined_round != nullptr);
    CHECK(host_round->choices.wormhead_rules.empty());
    CHECK(joined_round->choices.wormhead_rules.empty());
    CHECK(std::ranges::equal(host_round->choices.scheme, base.bytes()));
    CHECK(std::ranges::equal(joined_round->choices.scheme, base.bytes()));
    {
        const auto host_match = wh::game::Match::start_online({.choices = host_round->choices,
                                                               .links = host_round->links,
                                                               .before = std::nullopt,
                                                               .rounds_before = host_round->rounds_before},
                                                              match_game.folder().root(), folder_builtins,
                                                              wh::controls::default_bindings());
        const auto client_match = wh::game::Match::start_online({.choices = joined_round->choices,
                                                                 .links = joined_round->links,
                                                                 .before = std::nullopt,
                                                                 .rounds_before = joined_round->rounds_before},
                                                                match_game.folder().root(), folder_builtins,
                                                                wh::controls::default_bindings());
        REQUIRE(host_match.has_value());
        REQUIRE(client_match.has_value());
        CHECK_FALSE(host_match.value().simultaneous());
        CHECK_FALSE(client_match.value().simultaneous());
    }
    std::ignore = game.round_played({}, hosting.ui);
    std::ignore = joined.round_played({}, hosting.ui);
    REQUIRE(wh::test::until([&] {
        std::ignore = hosting.frame(game);
        std::ignore = joined.follow(hosting.ui, false, hosting.now_ms);
        return !joined.connected();
    }));
}

TEST_CASE("WORMHEAD lobby stays active after returning from a round and broadcasts new Turn mode edits", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::assets::WormheadTurnMode;
    using wh::wormnet::ListedGame;

    Hosting hosting;
    const wh::match_setup::test::SyntheticGame match_game;
    wh::testing::install_match_files(match_game);
    const wh::assets::BuiltinSchemes folder_builtins = wh::testing::folder_builtin_schemes(match_game.folder().root());
    const wh::app::HostingOptions options = hosting.local_options();
    HostGame game(wh::app::HostingOptions{options}, THROUGH_WORMNAT2);
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.choose_rules(true, hosting.ui);
    wh::app::MenuScreen menu = hosting.lobby_page();
    game.type_name("Return lobby");
    game.open("Ola", match_game.folder().root(), folder_builtins, ANY_RANDOM, hosting.ui);
    REQUIRE(game.opened());
    REQUIRE(game.wormhead_lobby());
    wh::testing::install_library_map(match_game, game.map_name());

    const auto team = [](std::string_view name) {
        wh::assets::Team saved;
        saved.name = wh::assets::make_team_name(name);
        return saved;
    };

    wh::app::JoinedGame joined;
    const ListedGame listed{.name = "Return lobby",
                            .host = "Ola",
                            .channel = "",
                            .topic = "",
                            .country = "",
                            .password = false,
                            .local_network = true,
                            .address = "127.0.0.1",
                            .port = options.game_at.port,
                            .id = 0};
    REQUIRE_FALSE(joined.join(listed, "Ewa", folder_builtins, ANY_RANDOM, hosting.ui));
    const auto tick = [&] {
        std::ignore = hosting.frame(game);
        return joined.follow(hosting.ui, true, hosting.now_ms);
    };
    const auto scheme_builtin_on_client = [&](std::int32_t expected) {
        const auto scheme = joined.scheme();
        return scheme.has_value() && scheme->builtin == expected;
    };
    const auto start_and_check = [&](bool expected_simultaneous) {
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            if (game.round() == nullptr) {
                game.start(match_game.folder().root(), ANY_RANDOM, hosting.ui);
            }
            return game.round() != nullptr && joined.round() != nullptr;
        }));
        const auto* const host_round = game.round();
        const auto* const joined_round = joined.round();
        REQUIRE(host_round != nullptr);
        REQUIRE(joined_round != nullptr);
        const auto host_match = wh::game::Match::start_online({.choices = host_round->choices,
                                                               .links = host_round->links,
                                                               .before = std::nullopt,
                                                               .rounds_before = host_round->rounds_before},
                                                              match_game.folder().root(), folder_builtins,
                                                              wh::controls::default_bindings());
        const auto client_match = wh::game::Match::start_online({.choices = joined_round->choices,
                                                                 .links = joined_round->links,
                                                                 .before = std::nullopt,
                                                                 .rounds_before = joined_round->rounds_before},
                                                                match_game.folder().root(), folder_builtins,
                                                                wh::controls::default_bindings());
        REQUIRE(host_match.has_value());
        REQUIRE(client_match.has_value());
        CHECK(host_match.value().simultaneous() == expected_simultaneous);
        CHECK(client_match.value().simultaneous() == expected_simultaneous);
    };

    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        return game.removable_players().size() == 1 && logged(hosting.logs, "in the game Return lobby of Ola") == 1;
    }));
    REQUIRE(game.bring_team(0, team("Robaki"), hosting.ui).has_value());
    REQUIRE(joined.bring_team(0, team("Krety"), hosting.ui).has_value());
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        return game.teams().size() == 2 && joined.teams().size() == 2;
    }));

    // Play the first match sequentially and return to the lobby.
    game.press_ready(hosting.ui);
    joined.press_ready(hosting.ui);
    start_and_check(false);
    CHECK(game.wormhead_lobby());

    const wh::game::OnlineRoundEnd finished{
        .over = {.end = lobby::RoundEnd::MATCH_OVER, .winner_alliance = 0, .counted = true},
        .rolling_seed = ANY_RANDOM,
        .played = std::nullopt};
    std::ignore = game.round_played(finished, hosting.ui);
    std::ignore = joined.round_played(finished, hosting.ui);
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        if (game.between_rounds()) {
            game.back_to_lobby(match_game.folder().root(), ANY_RANDOM, hosting.ui);
        }
        return !game.between_rounds() && !joined.between_rounds();
    }));

    // The game stays STARTED (off the lists), yet it is still a WORMHEAD lobby.
    CHECK_FALSE(game.opened());
    CHECK(game.wormhead_lobby());

    // Ready both players, edit Turn mode to Simultaneous, wait for the client
    // to clear readiness and receive the update, then start the next match.
    game.press_ready(hosting.ui);
    joined.press_ready(hosting.ui);
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        return joined.own_ready();
    }));
    menu.follow_lobby_wormhead(game.wormhead_lobby(), hosting.ui);
    menu.follow_lobby_scheme(game.scheme(), hosting.ui);
    CHECK(menu.apply_action("match:rules", hosting.ui) == wh::app::ScreenRequest::NONE);
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(menu.apply_input(wh::ui::KeyChanged{.key = wh::ui::Key::Q, .down = true}, hosting.ui));
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK(menu.apply_action("wormhead:turn-mode:up", hosting.ui) == wh::app::ScreenRequest::CHANGE_LOBBY_SCHEME);
    game.set_scheme(menu.lobby_scheme(), hosting.ui);
    CHECK_FALSE(game.take_scheme_notice().has_value());
    CHECK(game.scheme().wormhead_rules().turn_mode == WormheadTurnMode::SIMULTANEOUS);
    CHECK(menu.apply_input(wh::ui::KeyChanged{.key = wh::ui::Key::ESCAPE, .down = true}, hosting.ui));
    hosting.ui.update({.width = WIDE, .height = TALL});
    REQUIRE(wh::test::until([&] {
        CHECK_FALSE(tick().has_value());
        return !joined.own_ready() && scheme_builtin_on_client(wh::game::MatchScheme::CUSTOM);
    }));

    game.press_ready(hosting.ui);
    joined.press_ready(hosting.ui);
    start_and_check(true);

    std::ignore = game.round_played({}, hosting.ui);
    std::ignore = joined.round_played({}, hosting.ui);
    REQUIRE(wh::test::until([&] {
        std::ignore = hosting.frame(game);
        std::ignore = joined.follow(hosting.ui, false, hosting.now_ms);
        return !joined.connected();
    }));
    CHECK(hosting.logs.warnings().empty());
}

TEST_CASE("WORMHEAD lobby accepts Turn end Immediate for Sequential and Simultaneous and launches", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::assets::WormheadRules;
    using wh::assets::WormheadTurnEndPolicy;
    using wh::assets::WormheadTurnMode;
    using wh::wormnet::ListedGame;

    for (const WormheadTurnMode mode : {WormheadTurnMode::SEQUENTIAL, WormheadTurnMode::SIMULTANEOUS}) {
        CAPTURE(mode);
        Hosting hosting;
        const wh::match_setup::test::SyntheticGame match_game;
        wh::testing::install_match_files(match_game);
        const wh::assets::BuiltinSchemes folder_builtins =
            wh::testing::folder_builtin_schemes(match_game.folder().root());
        const wh::app::HostingOptions options = hosting.local_options();
        HostGame game(wh::app::HostingOptions{options}, THROUGH_WORMNAT2);
        game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
        game.choose_rules(true, hosting.ui);
        game.type_name("Immediate lobby");
        game.open("Ola", match_game.folder().root(), folder_builtins, ANY_RANDOM, hosting.ui);
        REQUIRE(game.opened());
        CHECK(game.wormhead_lobby());
        wh::testing::install_library_map(match_game, game.map_name());

        const auto team = [](std::string_view name) {
            wh::assets::Team saved;
            saved.name = wh::assets::make_team_name(name);
            return saved;
        };

        wh::app::JoinedGame joined;
        const ListedGame listed{.name = "Immediate lobby",
                                .host = "Ola",
                                .channel = "",
                                .topic = "",
                                .country = "",
                                .password = false,
                                .local_network = true,
                                .address = "127.0.0.1",
                                .port = options.game_at.port,
                                .id = 0};
        REQUIRE_FALSE(joined.join(listed, "Ewa", folder_builtins, ANY_RANDOM, hosting.ui));
        const auto tick = [&] {
            std::ignore = hosting.frame(game);
            return joined.follow(hosting.ui, true, hosting.now_ms);
        };
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            return game.removable_players().size() == 1 &&
                   logged(hosting.logs, "in the game Immediate lobby of Ola") == 1;
        }));
        REQUIRE(game.bring_team(0, team("Robaki"), hosting.ui).has_value());
        REQUIRE(joined.bring_team(0, team("Krety"), hosting.ui).has_value());
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            return game.teams().size() == 2 && joined.teams().size() == 2;
        }));

        // Simultaneous turns first, which also make the scheme the player's
        // own. The rules asked for then go to the lobby alone, since its
        // scheme is the same.
        wh::game::MatchScheme edited = game.scheme();
        edited.set_wormhead_rules(WormheadRules{.turn_mode = WormheadTurnMode::SIMULTANEOUS});
        game.set_scheme(edited, hosting.ui);
        CHECK_FALSE(game.take_scheme_notice().has_value());
        CHECK(game.scheme().wormhead_rules().turn_mode == WormheadTurnMode::SIMULTANEOUS);

        const WormheadRules rules{.turn_mode = mode, .turn_end = WormheadTurnEndPolicy::IMMEDIATE};
        edited = game.scheme();
        edited.set_wormhead_rules(rules);
        game.set_scheme(edited, hosting.ui);
        CHECK_FALSE(game.take_scheme_notice().has_value());
        CHECK(game.scheme().wormhead_rules().turn_mode == mode);
        CHECK(game.scheme().wormhead_rules().turn_end == WormheadTurnEndPolicy::IMMEDIATE);

        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            const auto scheme = joined.scheme();
            return scheme.has_value() && scheme->builtin == wh::game::MatchScheme::CUSTOM;
        }));
        game.press_ready(hosting.ui);
        joined.press_ready(hosting.ui);
        REQUIRE(wh::test::until([&] {
            CHECK_FALSE(tick().has_value());
            if (game.round() == nullptr) {
                game.start({}, ANY_RANDOM, hosting.ui);
            }
            return game.round() != nullptr && joined.round() != nullptr;
        }));
        const auto* const host_round = game.round();
        const auto* const joined_round = joined.round();
        REQUIRE(host_round != nullptr);
        REQUIRE(joined_round != nullptr);
        const auto encoded = wh::assets::write_wormhead_rules(rules);
        REQUIRE(encoded.has_value());
        CHECK(host_round->choices.wormhead_rules == *encoded);
        CHECK(joined_round->choices.wormhead_rules == *encoded);

        // Sessions borrow the lobby's links and must release them before teardown.
        {
            auto host_match = wh::game::Match::start_online({.choices = host_round->choices,
                                                             .links = host_round->links,
                                                             .before = std::nullopt,
                                                             .rounds_before = host_round->rounds_before},
                                                            match_game.folder().root(), folder_builtins,
                                                            wh::controls::default_bindings());
            auto client_match = wh::game::Match::start_online({.choices = joined_round->choices,
                                                               .links = joined_round->links,
                                                               .before = std::nullopt,
                                                               .rounds_before = joined_round->rounds_before},
                                                              match_game.folder().root(), folder_builtins,
                                                              wh::controls::default_bindings());
            REQUIRE(host_match.has_value());
            REQUIRE(client_match.has_value());
            const bool expected_simultaneous = mode == WormheadTurnMode::SIMULTANEOUS;
            CHECK(host_match.value().simultaneous() == expected_simultaneous);
            CHECK(client_match.value().simultaneous() == expected_simultaneous);
            CHECK(host_match->save_recording() == std::nullopt);
            CHECK(client_match->save_recording() == std::nullopt);
        }

        std::ignore = game.round_played({}, hosting.ui);
        std::ignore = joined.round_played({}, hosting.ui);
        REQUIRE(wh::test::until([&] {
            std::ignore = hosting.frame(game);
            std::ignore = joined.follow(hosting.ui, false, hosting.now_ms);
            return !joined.connected();
        }));
        CHECK(hosting.logs.warnings().empty());
    }
}

TEST_CASE("Add a bot brings a player the game plays itself into a WORMHEAD lobby, and goes as the game starts",
          "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::assets::WormheadTurnMode;
    using wh::ui::Key;

    Hosting hosting;
    const wh::match_setup::test::SyntheticGame match_game;
    wh::testing::install_match_files(match_game);
    const wh::assets::BuiltinSchemes folder_builtins = wh::testing::folder_builtin_schemes(match_game.folder().root());
    HostGame game(hosting.local_options(), THROUGH_WORMNAT2);
    const wh::app::MenuScreen menu = hosting.lobby_page();
    // No game takes a bot before it is hosted.
    game.add_bot(ANY_RANDOM, hosting.ui);
    CHECK_FALSE(game.opened());
    game.choose_place(ON_LOCAL_NETWORK, "Ola", hosting.ui);
    game.choose_rules(true, hosting.ui);
    game.type_password("worms");
    game.open("Ola", match_game.folder().root(), folder_builtins, ANY_RANDOM, hosting.ui);
    REQUIRE(game.opened());
    wh::testing::install_library_map(match_game, game.map_name());
    REQUIRE(hosting.run(game, [&] {
        hosting.ui.update({.width = WIDE, .height = TALL});
        return hosting.shows("lobby-add-bot");
    }));

    // The turns are one after the other at first, which no bot plays.
    REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "lobby-add-bot"));
    game.add_bot(ANY_RANDOM, hosting.ui);
    hosting.run_on(game);
    CHECK(game.removable_players().empty());
    wh::game::MatchScheme scheme = game.scheme();
    scheme.set_wormhead_rules({.turn_mode = WormheadTurnMode::SIMULTANEOUS});
    game.set_scheme(scheme, hosting.ui);

    // The bot comes in past the game's password, with its team, ready.
    game.add_bot(ANY_RANDOM, hosting.ui);
    REQUIRE(hosting.run(game, [&] { return game.teams().size() == 1 && game.removable_players().size() == 1; }));
    CHECK(game.removable_players().front() == "Bot1");
    CHECK(game.teams().front().name == "Bot 1");
    CHECK(logged(hosting.logs, "the bot Bot1 joins the game Ola's game") == 1);

    // The keys go from the players to Add a bot, to the ready switch, and
    // back.
    hosting.ui.update({.width = WIDE, .height = TALL});
    REQUIRE(wh::app::MenuScreen::focus(hosting.ui, "player-1"));
    CHECK(hosting.pressed(Key::DOWN) == "lobby-add-bot");
    CHECK(hosting.pressed(Key::DOWN) == "lobby-ready");
    CHECK(hosting.pressed(Key::UP) == "lobby-add-bot");
    CHECK(hosting.pressed(Key::UP) == "player-1");
    CHECK(hosting.pressed(Key::DOWN) == "lobby-add-bot");

    // The start takes Add a bot away, and its focus goes to the ready switch.
    game.press_ready(hosting.ui);
    REQUIRE(hosting.run(game, [&] {
        game.start(match_game.folder().root(), ANY_RANDOM, hosting.ui);
        return game.round() != nullptr;
    }));
    hosting.ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(hosting.shows("lobby-add-bot"));
    CHECK(wh::app::MenuScreen::focused(hosting.ui) == "lobby-ready");
}
