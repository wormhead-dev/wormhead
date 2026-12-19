// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/game_schemes.hh>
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
#include <pages/update_line.hh>
#include <pages/version_line.hh>
#include <screens/menu_screen.hh>

#include <wh/app/settings.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/menu/menu_page.hh>
#include <wh/network/endpoint.hh>
#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/round_over.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>
#include <wh/wormnet/hosted_game.hh>
#include <wh/wormnet/listed_game.hh>
#include <wh/wormnet/lobby/hosted_lobby.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <support/builtin_schemes_program.hh>
#include <support/captured_logs.hh>
#include <support/fake_wormnet.hh>
#include <support/loopback_ports.hh>
#include <support/scripted_host.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::app::JoinedGame;
using wh::app::Toast;
using wh::rmlui::UI;
using wh::wormnet::HostedLobby;
using wh::wormnet::HostedLobbyOptions;
using wh::wormnet::ListedGame;
using wh::wormnet::LobbyPlayer;

namespace {

constexpr int WIDE = 1280;
constexpr int TALL = 720;
// A frame of the test's clock.
constexpr std::uint64_t FRAME_MS = 10;
// How often a host calls its players back to the lobby after a round
// (HostedLobby, timer 4): the first call goes this long after the round.
constexpr std::uint64_t CALL_BACK_INTERVAL = 2000;
// The join's numbers where they don't matter.
constexpr std::uint32_t ANY_SEED = 1;
// The game's id in the fake server's answer to a Create.
constexpr std::int32_t WORMNET_ID = 3410;
constexpr std::string_view THIS_MACHINE = "127.0.0.1";
// An address of documentation's (RFC 5737), where the WormNET lists a game
// hosted directly; the page lists it at this machine.
constexpr std::string_view LISTED_AT = "192.0.2.7";

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

std::size_t logged(const wh::testing::CapturedLogs& logs, std::string_view text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(logs.logged(), [text](const wh::testing::Logged& entry) { return entry.text == text; }));
}

// The lobby page's model in a hidden window, games hosted on this machine
// by Ola, a WormNET of the test's own that lists them, and the frames of
// the host and of the player who joins from the app.
struct Joining {
    Joining()
        : window(must(wh::sdl::create_window("wh-app-core-tests", WIDE, TALL, wh::sdl::WindowState::NORMAL,
                                             wh::sdl::WindowMode::WINDOWED)))
        , device(must(wh::sdl::create_gpu_device()))
        , swapchain(must(wh::sdl::create_swapchain(device, window)))
        , ui(must(UI::create(device, swapchain))) {
        must(wh::app::add_lobby_model(ui));
    }

    // A game Ola hosts on the local network, at a port of its own.
    [[nodiscard]] HostedLobbyOptions local_game(std::string_view name) const {
        HostedLobbyOptions options;
        options.game.name = std::string(name);
        options.game.player = "Ola";
        options.game.game_at = {.address = wh::network::LOOPBACK, .port = wh::test::free_port()};
        options.lobby.scheme = {.builtin = 5, .modified = false, .body = {}};
        return options;
    }

    // A game Ola hosts directly in #AnythingGoes, which the WormNET lists by
    // its id.
    [[nodiscard]] HostedLobbyOptions room_game(std::string_view name) const {
        HostedLobbyOptions options = local_game(name);
        options.game.wormnet = wh::wormnet::HostedOnWormnet{.host = std::string(THIS_MACHINE),
                                                            .port = wormnet.port(),
                                                            .proxy = std::nullopt,
                                                            .address = std::string(LISTED_AT),
                                                            .channel = "#AnythingGoes",
                                                            .country = {}};
        return options;
    }

    // `hosted` as the WormNET page lists it: on the local network, or in
    // #AnythingGoes by `id`.
    [[nodiscard]] static ListedGame listed(const HostedLobbyOptions& hosted, std::optional<std::int32_t> id) {
        return {.name = hosted.game.name,
                .host = "Ola",
                .channel = id ? "#AnythingGoes" : "",
                .topic = "",
                .country = "",
                .password = false,
                .local_network = !id,
                .address = std::string(THIS_MACHINE),
                .port = hosted.game.game_at.port,
                .id = id.value_or(0)};
    }

    // A frame of WormNET, the games hosted and the player's; what the toast
    // says, when it says something.
    std::optional<Toast::Words> frame(const std::vector<HostedLobby*>& hosted, JoinedGame& joined, bool kept = true) {
        wormnet.update();
        for (HostedLobby* game : hosted) {
            game->update(static_cast<std::int64_t>(now_ms));
        }
        std::optional<Toast::Words> said = joined.follow(ui, kept, now_ms);
        if (said) {
            toasts.push_back(*said);
        }
        now_ms += FRAME_MS;
        return said;
    }

    // Frames until `done`. Whether it came.
    [[nodiscard]] bool run(const std::vector<HostedLobby*>& hosted, JoinedGame& joined,
                           const std::function<bool()>& done, bool kept = true) {
        return wh::test::until([&] {
            std::ignore = frame(hosted, joined, kept);
            return done();
        });
    }

    // The menu on the lobby page, as JOIN GAME opens it.
    [[nodiscard]] wh::app::MenuScreen lobby_page() {
        const std::filesystem::path base = must(wh::sdl::base_folder());
        for (const char* file : {"Nunito-Bold.ttf", "LilitaOne-Regular.ttf", "JetBrainsMono-Bold.ttf"}) {
            must(ui.load_font(base / "fonts" / file));
        }

        must(wh::app::add_host_game_model(ui));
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
        wh::app::MenuScreen menu = must(wh::app::MenuScreen::create(ui, {.folder = base}));
        for (const std::string_view action : {"game:join", "host:lobby"}) {
            std::ignore = menu.apply_action(action, ui);
        }
        REQUIRE(menu.page() == wh::menu::MenuPage::LOBBY);
        return menu;
    }

    // Whether the page, laid out again, shows the element `id` names.
    [[nodiscard]] bool shows(std::string_view id) {
        ui.update({.width = WIDE, .height = TALL});
        return ui.box("menu", id).has_value();
    }

    const wh::testing::CapturedLogs logs;
    wh::test::FakeWormnet wormnet;
    const wh::assets::BuiltinSchemes builtins = wh::assets::test::made_builtin_schemes();
    const wh::app::GameSchemes schemes{builtins};
    wh::sdl::Video video;
    wh::sdl::Window window;
    wh::sdl::GpuDevice device;
    wh::sdl::Swapchain swapchain;
    UI ui;
    std::vector<Toast::Words> toasts;
    std::uint64_t now_ms = 0;
};

std::vector<std::string> nicks(const HostedLobby& hosted) {
    std::vector<std::string> in;
    for (const LobbyPlayer& player : hosted.players()) {
        in.push_back(player.nick);
    }

    return in;
}

}  // namespace

TEST_CASE("a game listed in a room is joined by its id and the player's WormNET nick, and left with the lobby",
          "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    const HostedLobbyOptions options = joining.room_game("Garden");
    const ListedGame game = Joining::listed(options, WORMNET_ID);
    HostedLobby hosted(HostedLobbyOptions(options), joining.schemes, 0);
    JoinedGame joined;
    REQUIRE(joining.run({&hosted}, joined, [&] { return hosted.game().status() == wh::wormnet::HostedStatus::OPEN; }));
    REQUIRE(hosted.game().game_id() == std::format("{}", WORMNET_ID));
    CHECK_FALSE(joined.joined());

    // The nick WormNET would take for the name.
    REQUIRE_FALSE(joined.join(game, "Ewa Kowalska", joining.builtins, ANY_SEED, joining.ui));
    CHECK(joined.joined());
    REQUIRE(joining.run({&hosted}, joined, [&] { return hosted.players().size() == 2; }));
    CHECK(nicks(hosted) == std::vector<std::string>{"Ola", "EwaKowalska"});
    CHECK(logged(joining.logs, std::format("joining the game Garden of Ola at 127.0.0.1:{} as EwaKowalska",
                                           options.game.game_at.port)) == 1);
    REQUIRE(joining.run({&hosted}, joined, [&] { return logged(joining.logs, "in the game Garden of Ola") == 1; }));

    // The menu leaves the lobby: the player leaves the game, and the
    // connection goes once the host was told.
    REQUIRE(joining.run({&hosted}, joined, [&] { return hosted.players().size() == 1 && !joined.connected(); }, false));
    CHECK_FALSE(joined.joined());
    CHECK(logged(joining.logs, "leaving the game Garden") == 1);
    CHECK(joining.toasts.empty());
    CHECK(joining.logs.warnings().empty());
}

TEST_CASE("a join the game turns away says why once, on a toast, and the lobby stays until the menu leaves it",
          "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // A game on the local network, listed as a room's: its host takes the
    // local network's id alone.
    Joining joining;
    const HostedLobbyOptions options = joining.local_game("Garden");
    HostedLobby hosted(HostedLobbyOptions(options), joining.schemes, 0);
    JoinedGame joined;
    REQUIRE_FALSE(joined.join(Joining::listed(options, WORMNET_ID), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    REQUIRE(joining.run({&hosted}, joined, [&] { return !joining.toasts.empty(); }));
    CHECK(joining.toasts == std::vector<Toast::Words>{{.heading = "You couldn't join",
                                                       .name = "Garden",
                                                       .reason = "It takes its players from WormNET's list only."}});
    CHECK(logged(joining.logs, "couldn't join the game Garden: It takes its players from WormNET's list only.") == 1);

    // The frames after say nothing more, and the lobby page still shows it.
    for (int frame = 0; frame < 10; ++frame) {
        std::ignore = joining.frame({&hosted}, joined);
    }
    CHECK(joining.toasts.size() == 1);
    CHECK(joined.joined());
    REQUIRE(joining.run({&hosted}, joined, [&] { return !joined.connected(); }, false));
    CHECK(logged(joining.logs, "leaving the game Garden") == 0);
    CHECK(hosted.players().size() == 1);
}

TEST_CASE("a game whose WORMHEAD rules this build can't play turns the player away, and a default block is joined",
          "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    HostedLobbyOptions options = joining.local_game("Garden");
    // A valid block with ghost worms enabled: active rules this build can't play.
    options.lobby.wormhead_rules = {1, 1, 4, 0, 1, 0, 1};
    HostedLobby hosted(HostedLobbyOptions(options), joining.schemes, 0);
    JoinedGame joined;
    REQUIRE_FALSE(joined.join(Joining::listed(options, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    REQUIRE(joining.run({&hosted}, joined, [&] { return !joining.toasts.empty(); }));
    CHECK(joining.toasts ==
          std::vector<Toast::Words>{{.heading = "You couldn't join",
                                     .name = "Garden",
                                     .reason = "This version of WORMHEAD can't play the game's rules."}});
    CHECK(logged(joining.logs,
                 "couldn't join the game Garden: This version of WORMHEAD can't play the game's rules.") == 1);
    CHECK(hosted.players().size() == 1);

    // The default block with no active rule is answered and joins.
    HostedLobbyOptions allowed = joining.local_game("Pond");
    allowed.lobby.wormhead_rules = {1};
    HostedLobby pond(HostedLobbyOptions(allowed), joining.schemes, 0);
    REQUIRE_FALSE(joined.join(Joining::listed(allowed, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    REQUIRE(joining.run({&pond}, joined, [&] { return pond.players().size() == 2; }));
    CHECK(joined.joined());
    CHECK(joining.toasts.size() == 1);
}

TEST_CASE("a game advertising simultaneous turns with settle or immediate is joined", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    for (const auto& [name, policy] : {std::pair{"Settle", wh::assets::WormheadTurnEndPolicy::SETTLE},
                                       std::pair{"Immediate", wh::assets::WormheadTurnEndPolicy::IMMEDIATE}}) {
        CAPTURE(name);
        Joining joining;
        HostedLobbyOptions options = joining.local_game(name);
        const auto simultaneous = wh::assets::write_wormhead_rules(
            {.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS, .turn_end = policy});
        REQUIRE(simultaneous.has_value());
        options.lobby.wormhead_rules = *simultaneous;
        HostedLobby hosted(HostedLobbyOptions(options), joining.schemes, 0);
        JoinedGame joined;
        REQUIRE_FALSE(
            joined.join(Joining::listed(options, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
        REQUIRE(joining.run({&hosted}, joined, [&] { return hosted.players().size() == 2; }));
        CHECK(joined.joined());
        CHECK(joining.toasts.empty());
    }
}

TEST_CASE("a game its host closes puts the player out of it, on a toast", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    const HostedLobbyOptions options = joining.local_game("Garden");
    HostedLobby hosted(HostedLobbyOptions(options), joining.schemes, 0);
    JoinedGame joined;
    REQUIRE_FALSE(joined.join(Joining::listed(options, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    REQUIRE(joining.run({&hosted}, joined, [&] { return hosted.players().size() == 2; }));
    REQUIRE(joining.run({&hosted}, joined, [&] { return logged(joining.logs, "in the game Garden of Ola") == 1; }));
    // With no round, a refused one is nothing: the toast says why the game
    // ended.
    CHECK_FALSE(joined.round_refused("Computer teams don't play online yet.", joining.ui));
    CHECK(logged(joining.logs, "a round of the game Garden didn't end") == 0);

    hosted.close();
    REQUIRE(joining.run({&hosted}, joined, [&] { return !joining.toasts.empty(); }));
    CHECK(joining.toasts == std::vector<Toast::Words>{{.heading = "You're out of the game",
                                                       .name = "Garden",
                                                       .reason = "The game closed, or the connection to it broke."}});
    CHECK(logged(joining.logs, "out of the game Garden: The game closed, or the connection to it broke.") == 1);
}

TEST_CASE("a player its host sends away is told the host removed it, on a toast", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    const HostedLobbyOptions options = joining.local_game("Garden");
    HostedLobby hosted(HostedLobbyOptions(options), joining.schemes, 0);
    JoinedGame joined;
    REQUIRE_FALSE(joined.join(Joining::listed(options, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    REQUIRE(joining.run({&hosted}, joined, [&] { return logged(joining.logs, "in the game Garden of Ola") == 1; }));

    wh::protocol::lobby::Host* host = hosted.lobby();
    REQUIRE(host != nullptr);
    host->kick(1);
    REQUIRE(joining.run({&hosted}, joined, [&] { return !joining.toasts.empty(); }));
    CHECK(joining.toasts == std::vector<Toast::Words>{{.heading = "You're out of the game",
                                                       .name = "Garden",
                                                       .reason = "The host removed you from the game."}});
}

TEST_CASE("a game listed with an address too long to keep isn't joined, and a toast says why", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    ListedGame game = Joining::listed(joining.local_game("Garden"), WORMNET_ID);
    game.address.clear();
    JoinedGame joined;
    CHECK(joined.join(game, "Ewa", joining.builtins, ANY_SEED, joining.ui) ==
          Toast::Words{.heading = "You couldn't join", .name = "Garden", .reason = "Its host's address is too long."});
    CHECK_FALSE(joined.joined());
    CHECK_FALSE(joined.connected());
    CHECK(logged(joining.logs, "couldn't join the game Garden: Its host's address is too long.") == 1);
}

TEST_CASE("the player brings its saved teams into a game joined, and takes back the one it presses", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    const wh::app::MenuScreen menu = joining.lobby_page();
    const HostedLobbyOptions options = joining.local_game("Garden");
    HostedLobby hosted(HostedLobbyOptions(options), joining.schemes, 0);
    JoinedGame joined;
    const auto saved = [](std::string_view name) {
        wh::assets::Team team;
        team.name = wh::assets::make_team_name(name);
        return team;
    };
    // Not in a game, nor yet in its lobby: nothing goes.
    CHECK_FALSE(joined.bring_team(0, saved("Krety"), joining.ui));
    CHECK(joined.teams().empty());
    REQUIRE_FALSE(joined.join(Joining::listed(options, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    CHECK_FALSE(joined.bring_team(0, saved("Krety"), joining.ui));
    // Nor does Add your team show until the player is in the lobby.
    CHECK_FALSE(joining.shows("team-0"));
    REQUIRE(joining.run({&hosted}, joined, [&] { return logged(joining.logs, "in the game Garden of Ola") == 1; }));
    CHECK(joining.shows("team-0"));

    // A computer team doesn't go, and asks the host for nothing.
    wh::assets::Team computer = saved("CPU 1");
    computer.cpu_level = 1;
    CHECK_FALSE(joined.bring_team(2, computer, joining.ui));
    CHECK(logged(joining.logs, "the game Garden takes no computer team from place 2 of the team file") == 1);

    // Each takes the first free place.
    CHECK(joined.bring_team(3, saved("Krety"), joining.ui) == std::size_t{0});
    CHECK(logged(joining.logs, "the team Krety goes to the game Garden") == 1);
    // One at a time.
    CHECK_FALSE(joined.bring_team(4, saved("Mrowki"), joining.ui));
    REQUIRE(joining.run({&hosted}, joined, [&] { return joined.teams().size() == 1; }));
    CHECK(joined.bring_team(4, saved("Mrowki"), joining.ui) == std::size_t{1});
    REQUIRE(joining.run({&hosted}, joined, [&] { return hosted.teams().size() == 2; }));
    REQUIRE(joining.run({&hosted}, joined, [&] { return joined.teams() == hosted.teams(); }));
    CHECK(hosted.teams()[0].owner == "Ewa");

    // The second taken back, not the first; a slot with no team, nothing.
    joined.take_back_team(wh::protocol::lobby::TEAM_SLOTS, joining.ui);
    joined.take_back_team(hosted.teams()[1].slot, joining.ui);
    CHECK(logged(joining.logs, "the team Mrowki leaves the game Garden") == 1);
    REQUIRE(joining.run({&hosted}, joined, [&] { return hosted.teams().size() == 1; }));
    CHECK(hosted.teams()[0].name == "Krety");

    // The host's own team of a name comes first: the game didn't take it.
    REQUIRE(joined.bring_team(5, saved("Zuki"), joining.ui));
    REQUIRE(hosted.bring_team(1, wh::assets::loaded_team(saved("Zuki"))));
    REQUIRE(joining.run({&hosted}, joined,
                        [&] { return logged(joining.logs, "the game Garden didn't take the team Zuki") == 1; }));
    CHECK(joining.logs.warnings().empty());
}

TEST_CASE("a game joined while the player is in another leaves the one before", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    const HostedLobbyOptions garden_options = joining.local_game("Garden");
    const HostedLobbyOptions pond_options = joining.local_game("Pond");
    HostedLobby garden(HostedLobbyOptions(garden_options), joining.schemes, 0);
    HostedLobby pond(HostedLobbyOptions(pond_options), joining.schemes, 0);
    JoinedGame joined;
    REQUIRE_FALSE(
        joined.join(Joining::listed(garden_options, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    REQUIRE(joining.run({&garden, &pond}, joined, [&] { return garden.players().size() == 2; }));

    REQUIRE_FALSE(
        joined.join(Joining::listed(pond_options, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    REQUIRE(joining.run({&garden, &pond}, joined,
                        [&] { return garden.players().size() == 1 && pond.players().size() == 2; }));
    CHECK(logged(joining.logs, "leaving the game Garden") == 1);
    CHECK(joined.joined());
    CHECK(joining.toasts.empty());
}

TEST_CASE("the player says its lines in a game joined, and /afk keeps it ready with the host until it types again",
          "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    const HostedLobbyOptions options = joining.local_game("Garden");
    HostedLobby hosted(HostedLobbyOptions(options), joining.schemes, 0);
    JoinedGame joined;
    // With no game, nothing goes.
    joined.type_line("hej");
    joined.say_line("hej", joining.ui);
    joined.press_ready(joining.ui);
    REQUIRE_FALSE(joined.join(Joining::listed(options, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    REQUIRE(joining.run({&hosted}, joined, [&] { return logged(joining.logs, "in the game Garden of Ola") == 1; }));

    joined.type_line("hej");
    joined.say_line("hej", joining.ui);
    REQUIRE(joining.run({&hosted}, joined, [&] { return hosted.chat().size() == 1; }));
    CHECK(hosted.chat().front() ==
          wh::wormnet::LobbyChatLine{.kind = wh::wormnet::ChatKind::EVERYONE, .from = "Ewa", .to = "", .text = "hej"});

    // Away, the player turns ready as the host does.
    wh::assets::Team robaki;
    robaki.name = wh::assets::make_team_name("Robaki");
    REQUIRE(hosted.bring_team(0, wh::assets::loaded_team(robaki)));
    joined.type_line("/afk");
    joined.say_line("/afk", joining.ui);
    CHECK(logged(joining.logs, "away in the game Garden") == 1);
    REQUIRE(hosted.press_ready());
    REQUIRE(joining.run({&hosted}, joined, [&] { return hosted.players()[1].ready; }));
    CHECK(hosted.chat().size() == 1);

    // Say then holds what the page shows: the same text again is no typing,
    // and a key typed is.
    const std::string notice = "You're away: you are ready whenever the host is. Type here to come back.";
    joined.type_line(notice);
    CHECK(logged(joining.logs, "back in the game Garden") == 0);
    joined.type_line(notice + "x");
    CHECK(logged(joining.logs, "back in the game Garden") == 1);

    // The ready stays, until the switch turns it over.
    joined.press_ready(joining.ui);
    REQUIRE(joining.run({&hosted}, joined, [&] { return !hosted.players()[1].ready; }));
    CHECK(joining.logs.warnings().empty());
}

TEST_CASE("a key typed in Say after /afk brings the player back: the host's ready no longer readies it", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    const wh::app::MenuScreen menu = joining.lobby_page();
    // A host the test plays, so the start below comes after the host's ready.
    wh::test::ScriptedHost host("Ola", "Ewa");
    JoinedGame joined;
    const ListedGame game{.name = "Garden",
                          .host = "Ola",
                          .channel = "",
                          .topic = "",
                          .country = "",
                          .password = false,
                          .local_network = true,
                          .address = std::string(THIS_MACHINE),
                          .port = host.port(),
                          .id = 0};
    REQUIRE_FALSE(joined.join(game, "Ewa", joining.builtins, ANY_SEED, joining.ui));
    const auto hosting = [&](const std::function<bool()>& done) {
        return joining.run({}, joined, [&] {
            host.update();
            return done();
        });
    };
    REQUIRE(hosting([&] { return logged(joining.logs, "in the game Garden of Ola") == 1; }));

    joined.type_line("/afk");
    joined.say_line("/afk", joining.ui);
    REQUIRE(logged(joining.logs, "away in the game Garden") == 1);
    joined.type_line("h");
    CHECK(logged(joining.logs, "back in the game Garden") == 1);

    // The host turns ready, then starts. Once the start shows, the player
    // read the ready; a line it says then comes after any ready of its own.
    namespace lobby = wh::protocol::lobby;
    host.send(lobby::ready_flag({.ready = 1, .row = 0}));
    host.send(lobby::start_game({.seed = 9, .logic_version = 500}));
    REQUIRE(hosting([&] { return joining.shows("lobby-start-line"); }));
    joined.say_line("hej", joining.ui);
    const std::string_view said = "hej";
    REQUIRE(hosting([&] { return !std::ranges::search(host.received, said).empty(); }));
    const std::vector<std::uint8_t> readied =
        wh::protocol::framing::frame(wh::protocol::framing::Channel::LOBBY,
                                     lobby::ready_flag({.ready = 1, .row = wh::test::ScriptedHost::PLAYER_ROW}));
    CHECK(std::ranges::search(host.received, readied).empty());
}

TEST_CASE(
    "a game with a password shows the password window as its host asks, and the password typed lets the "
    "player in",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    const wh::app::MenuScreen menu = joining.lobby_page();
    HostedLobbyOptions options = joining.local_game("Garden");
    options.lobby.password = "Caf\u00e9";
    HostedLobby hosted(HostedLobbyOptions(options), joining.schemes, 0);
    JoinedGame joined;
    // With no game, nothing is asked, and nothing goes.
    CHECK_FALSE(joined.password_asked());
    CHECK(joined.password_window() == wh::app::PasswordWindow{});
    joined.type_password("Caf\u00e9");
    joined.give_password(joining.ui);

    REQUIRE_FALSE(joined.join(Joining::listed(options, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    CHECK_FALSE(joining.shows("lobby-password"));
    REQUIRE(joining.run({&hosted}, joined, [&] { return joined.password_asked(); }));
    CHECK(joining.shows("lobby-password"));
    CHECK(joining.shows("lobby-password-time"));
    CHECK_FALSE(joining.shows("lobby-sending"));
    // The 30 s count from the frame the host asked in.
    CHECK(joined.password_window() ==
          wh::app::PasswordWindow{.shown = true, .left_ms = wh::protocol::lobby::PASSWORD_TIMEOUT});

    // An empty box gives nothing, and the window stays, its seconds stopped.
    joined.give_password(joining.ui);
    CHECK(joined.password_asked());
    CHECK(joining.shows("lobby-password"));
    CHECK(joined.password_window() == wh::app::PasswordWindow{.shown = true, .left_ms = std::nullopt});

    // The password the player typed lets it in, and the window goes.
    joined.type_password("Caf\u00e9");
    joined.give_password(joining.ui);
    CHECK(logged(joining.logs, "the password goes to the game Garden") == 1);
    CHECK_FALSE(joined.password_asked());
    CHECK_FALSE(joined.password_window().shown);
    // The window goes at once, the joining line says the password is on its
    // way, and JOIN, with nothing new typed, gives nothing more.
    CHECK_FALSE(joining.shows("lobby-password"));
    CHECK(joining.shows("lobby-sending"));
    joined.give_password(joining.ui);
    CHECK(logged(joining.logs, "the password goes to the game Garden") == 1);
    REQUIRE(joining.run({&hosted}, joined, [&] { return logged(joining.logs, "in the game Garden of Ola") == 1; }));
    CHECK_FALSE(joining.shows("lobby-password"));
    CHECK_FALSE(joining.shows("lobby-sending"));
    CHECK(nicks(hosted) == std::vector<std::string>{"Ola", "Ewa"});
    CHECK(joining.toasts.empty());
    CHECK(joining.logs.warnings().empty());
}

TEST_CASE("a password not given within 30 s of the host's ask ends the join, on a toast", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    HostedLobbyOptions options = joining.local_game("Garden");
    options.lobby.password = "secret";
    HostedLobby hosted(HostedLobbyOptions(options), joining.schemes, 0);
    JoinedGame joined;
    REQUIRE_FALSE(joined.join(Joining::listed(options, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    REQUIRE(joining.run({&hosted}, joined, [&] { return joined.password_asked(); }));

    // Typed, but not given.
    joined.type_password("secret");
    joining.now_ms += static_cast<std::uint64_t>(wh::protocol::lobby::PASSWORD_TIMEOUT);
    REQUIRE(joining.run({&hosted}, joined, [&] { return !joining.toasts.empty(); }));
    CHECK(joining.toasts ==
          std::vector<Toast::Words>{
              {.heading = "You couldn't join", .name = "Garden", .reason = "No password was given in time."}});
    CHECK_FALSE(joined.password_asked());
    CHECK(hosted.players().size() == 1);
}

TEST_CASE(
    "a start while the player isn't ready shows under its switch, and its ready puts the player in the round, "
    "which one this machine can't play ends",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    Joining joining;
    const wh::app::MenuScreen menu = joining.lobby_page();
    // The app's own host starts only with every player ready: a host the
    // test plays sends the start.
    wh::test::ScriptedHost host("Ola", "Ewa");
    JoinedGame joined;
    const ListedGame game{.name = "Garden",
                          .host = "Ola",
                          .channel = "",
                          .topic = "",
                          .country = "",
                          .password = false,
                          .local_network = true,
                          .address = std::string(THIS_MACHINE),
                          .port = host.port(),
                          .id = 0};
    REQUIRE_FALSE(joined.join(game, "Ewa", joining.builtins, ANY_SEED, joining.ui));
    const auto hosting = [&](const std::function<bool()>& done) {
        return joining.run({}, joined, [&] {
            host.update();
            return done();
        });
    };
    REQUIRE(hosting([&] { return logged(joining.logs, "in the game Garden of Ola") == 1; }));
    CHECK(joining.shows("lobby-ready"));
    CHECK_FALSE(joining.shows("lobby-start-line"));

    host.send(wh::protocol::lobby::start_game({.seed = 9, .logic_version = 500}));
    REQUIRE(hosting([&] { return joining.shows("lobby-start-line"); }));
    CHECK(joining.toasts.empty());
    joined.press_ready(joining.ui);
    // The start is no end: the player is in the round, which the match plays.
    REQUIRE(hosting([&] { return joined.round() != nullptr; }));
    CHECK(joined.round()->choices.seed == 9);
    CHECK_FALSE(joined.round()->next_round);
    CHECK(joining.toasts.empty());

    // A round this machine can't play goes back as one that didn't end: the
    // join ends, and the toast says why.
    CHECK_FALSE(joined.round_refused("Computer teams don't play online yet.", joining.ui));
    CHECK(joined.round() == nullptr);
    REQUIRE(hosting([&] { return !joining.toasts.empty(); }));
    CHECK(joining.toasts.back() == Toast::Words{.heading = "You're out of the game",
                                                .name = "Garden",
                                                .reason = "Computer teams don't play online yet."});
    CHECK(logged(joining.logs, "a round of the game Garden didn't end") == 1);
    // Refused again, with no round: nothing.
    CHECK_FALSE(joined.round_refused("Again.", joining.ui));
    CHECK(joining.toasts.size() == 1);
    CHECK(logged(joining.logs, "a round of the game Garden didn't end") == 1);

    // The next game joined ends for its own reason.
    wh::test::ScriptedHost next("Ola", "Ewa");
    ListedGame pond = game;
    pond.name = "Pond";
    pond.port = next.port();
    REQUIRE_FALSE(joined.join(pond, "Ewa", joining.builtins, ANY_SEED, joining.ui));
    const auto hosting_next = [&](const std::function<bool()>& done) {
        return joining.run({}, joined, [&] {
            next.update();
            return done();
        });
    };
    REQUIRE(hosting_next([&] { return logged(joining.logs, "in the game Pond of Ola") == 1; }));
    next.close();
    REQUIRE(hosting_next([&] { return joining.toasts.size() == 2; }));
    CHECK(joining.toasts.back() == Toast::Words{.heading = "You're out of the game",
                                                .name = "Pond",
                                                .reason = "The game closed, or the connection to it broke."});
}

TEST_CASE(
    "between rounds a joined player's page shows the round's banner and Say, whose lines reach the host, and its "
    "ready switch once everyone is back, but not once the match is over",
    "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    namespace lobby = wh::protocol::lobby;
    constexpr std::uint32_t SEED = 7;
    constexpr std::uint32_t ROLLED_SEED = 8;

    Joining joining;
    const wh::app::MenuScreen menu = joining.lobby_page();
    const HostedLobbyOptions options = joining.local_game("Garden");
    HostedLobby hosted(HostedLobbyOptions(options), joining.schemes, 0);
    JoinedGame joined;
    CHECK_FALSE(joined.between_rounds());
    REQUIRE_FALSE(joined.join(Joining::listed(options, std::nullopt), "Ewa", joining.builtins, ANY_SEED, joining.ui));
    const auto run = [&](const std::function<bool()>& done) { return joining.run({&hosted}, joined, done); };
    REQUIRE(run([&] { return logged(joining.logs, "in the game Garden of Ola") == 1; }));
    CHECK_FALSE(joined.between_rounds());
    const auto team = [](std::string_view name) {
        wh::assets::Team saved;
        saved.name = wh::assets::make_team_name(name);
        return saved;
    };
    REQUIRE(hosted.bring_team(0, wh::assets::loaded_team(team("Robaki"))));
    REQUIRE(joined.bring_team(0, team("Krety"), joining.ui));
    REQUIRE(run([&] { return hosted.teams().size() == 2 && joined.teams().size() == 2; }));
    joined.press_ready(joining.ui);
    REQUIRE(run([&] { return hosted.players().size() == 2 && hosted.players()[1].ready; }));
    REQUIRE(hosted.press_ready());
    REQUIRE(run([&] { return hosted.start_state().startable; }));
    REQUIRE(hosted.start(SEED));
    REQUIRE(run([&] { return hosted.round() != nullptr && joined.round() != nullptr; }));
    CHECK_FALSE(joined.between_rounds());

    // The round played on both, the match going on: the end screen, with
    // the round's banner, and the ready switch once the player is back.
    const auto played = [&](lobby::RoundEnd end) {
        const lobby::RoundOver over{.end = end, .winner_alliance = 0, .counted = true};
        hosted.round_played(over, ROLLED_SEED, static_cast<std::int64_t>(joining.now_ms));
        CHECK_FALSE(joined.round_played({.over = over, .rolling_seed = 0, .played = std::nullopt}, joining.ui));
        // The test's clock goes on to the host's first call back. A frame at
        // a time, that is 200 frames, which can take longer than a wait lasts
        // on Windows, where each frame's 1 ms sleep can last a 15.6 ms tick.
        joining.now_ms += CALL_BACK_INTERVAL;
    };
    const auto host_heard = [&](std::string_view text) {
        return std::ranges::any_of(hosted.chat(), [&](const wh::wormnet::LobbyChatLine& line) {
            return line.from == "Ewa" && line.text == text;
        });
    };
    played(lobby::RoundEnd::NEXT_ROUND);
    CHECK(joined.between_rounds());
    CHECK(joining.shows("lobby-banner-title"));
    REQUIRE(run([&] { return hosted.everyone_back() && joining.shows("lobby-ready"); }));
    CHECK(joining.shows("lobby-say"));
    joined.say_line("gg", joining.ui);
    REQUIRE(run([&] { return host_heard("gg"); }));

    // The next round takes the match: the match-over screen, which has no
    // ready switch, everyone back. The host cleared every ready flag but
    // told no one, so the player's own still stands from the lobby: a press
    // takes it back, and a press once the host's echo is back readies it.
    REQUIRE(run([&] {
        if (hosted.players()[1].ready) {
            return true;
        }

        joined.press_ready(joining.ui);
        return false;
    }));
    REQUIRE(hosted.press_ready());
    REQUIRE(hosted.start_next_round());
    REQUIRE(run([&] { return hosted.round() != nullptr && joined.round() != nullptr; }));
    played(lobby::RoundEnd::MATCH_OVER);
    CHECK(joined.between_rounds());
    REQUIRE(run([&] { return hosted.everyone_back(); }));
    constexpr int FRAMES = 3;
    for (int frame = 0; frame < FRAMES; ++frame) {
        std::ignore = joining.frame({&hosted}, joined);
    }
    CHECK(joining.shows("lobby-banner-title"));
    CHECK_FALSE(joining.shows("lobby-ready"));
    CHECK(joining.shows("lobby-say"));
    joined.say_line("well played", joining.ui);
    REQUIRE(run([&] { return host_heard("well played"); }));
    CHECK(joining.logs.warnings().empty());
}
