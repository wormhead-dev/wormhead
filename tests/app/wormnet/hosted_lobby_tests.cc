// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>
#include <wh/protocol/lan/discovery.hh>
#include <wh/protocol/lobby/chat_box.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/version_info.hh>
#include <wh/wormnet/hosted_game.hh>
#include <wh/wormnet/lobby/hosted_lobby.hh>

#include <support/fake_wormnat.hh>
#include <support/fake_wormnet.hh>
#include <support/lobby.hh>
#include <support/lobby_player.hh>
#include <support/loopback_ports.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::network::TcpStream;
using wh::protocol::test::FakeSchemes;
using wh::protocol::test::map_name;
using wh::test::FakeWormnat;
using wh::test::FakeWormnet;
using Player = wh::test::LobbyPlayer;
using wh::test::until;
using wh::wormnet::ChatKind;
using wh::wormnet::HostedLobby;
using wh::wormnet::HostedLobbyOptions;
using wh::wormnet::HostedStatus;
using wh::wormnet::LobbyChatLine;
using wh::wormnet::LobbyPlayer;
using wh::wormnet::LobbyRefusal;
using wh::wormnet::LobbyStart;
using wh::wormnet::LobbyTeamRow;
using wh::wormnet::UnplayablePlayer;

namespace {

namespace lobby = wh::protocol::lobby;

constexpr std::string_view THIS_MACHINE = "127.0.0.1";
// The game's id in the fake server's answer to a Create.
constexpr std::string_view GAME_ID = "3410";
// 127.0.0.1 as WA.exe's lobby is given a player's address.
constexpr std::uint32_t THIS_MACHINE_IN_LOBBY = 0x0100'007F;
// A frame of the test's clock: the lobby's pass runs once a frame.
constexpr std::int64_t FRAME = 10;
// A team's worms, as WA.exe's host steps them, and its last colour, cyan.
constexpr std::uint8_t FEWEST_WORMS = 1;
constexpr std::uint8_t MOST_WORMS = 8;
constexpr std::uint8_t LAST_COLOUR = 5;
// A join's version words, which carry its logic version on top of these.
constexpr std::uint32_t FIRST_VERSION_BASE = 16'000'000;
constexpr std::uint32_t THIRD_VERSION_BASE = 17'000'000;
// The last logic version whose join names no game.
constexpr std::uint32_t UNNAMED_VERSION = 159;
// A chat line's text near the longest a lobby message carries, and far
// more than a system holds for a connection nobody reads.
constexpr std::size_t LONG_LINE = 60'000;
constexpr std::size_t FILLING = std::size_t{8} * 1024 * 1024;
// Frames enough for a player to read FILLING many times over: TcpStream
// reads 16 chunks of 4 KiB a frame at most, so FILLING alone takes 128,
// and the long line and the close a few more.
constexpr int DRAIN_FRAMES = 2000;

lobby::HostOptions lobby_options() {
    lobby::HostOptions options;
    options.scheme = {.builtin = 5, .modified = false, .body = {}};
    options.map.named = map_name("Generated");
    return options;
}

// A WormNET and a proxy for a game to be hosted on, both on this machine,
// the players the test plays, and the clock.
struct Hosting {
    FakeWormnet wormnet;
    FakeWormnat proxy;
    FakeSchemes schemes;
    std::uint16_t game_port = wh::test::free_port();
    std::vector<std::unique_ptr<Player>> players;
    std::int64_t now = 0;

    // A game nobody is told of: players connect to its port.
    [[nodiscard]] HostedLobbyOptions local_game() const {
        HostedLobbyOptions options;
        options.game.name = "Garden";
        options.game.player = "Ola";
        options.game.game_at = {.address = wh::network::LOOPBACK, .port = game_port};
        options.lobby = lobby_options();
        return options;
    }

    // A game on WormNET, through the proxy.
    [[nodiscard]] HostedLobbyOptions wormnet_game() const {
        HostedLobbyOptions options = local_game();
        options.game.wormnet = wh::wormnet::HostedOnWormnet{
            .host = std::string(THIS_MACHINE),
            .port = wormnet.port(),
            .proxy = wh::wormnet::WormnatProxy{.host = std::string(THIS_MACHINE), .port = proxy.port()},
            .address = {},
            .channel = "#AnythingGoes",
            .country = {}};
        return options;
    }

    // A player more, at `port`.
    Player& join(std::string_view nick, std::string_view game_id, std::uint16_t port,
                 std::optional<std::string> password = std::nullopt) {
        players.push_back(std::make_unique<Player>(nick, game_id, port, schemes, std::move(password)));
        return *players.back();
    }

    // A frame of everyone, and the clock `step` milliseconds on.
    void frame(HostedLobby& hosted, std::int64_t step = FRAME) {
        wormnet.update();
        proxy.update();
        hosted.update(now);
        for (const std::unique_ptr<Player>& player : players) {
            player->update(now);
        }
        now += step;
    }

    // Frames of everyone until `done`, `step` milliseconds apart. Whether
    // it came.
    [[nodiscard]] bool run(HostedLobby& hosted, const std::function<bool()>& done, std::int64_t step = FRAME) {
        return until([&] {
            frame(hosted, step);
            return done();
        });
    }

    // Frames of everyone until `done`, `most` of them at most however long
    // they take: for a wait as long as the bytes to move, which a busy
    // machine makes slower but not longer in frames. Whether it came.
    [[nodiscard]] bool run_frames(HostedLobby& hosted, const std::function<bool()>& done, int most) {
        for (int count = 0; count < most; ++count) {
            frame(hosted);
            if (done()) {
                return true;
            }
        }

        return false;
    }

    // Frames until `player` is in the lobby, or its join ended.
    [[nodiscard]] bool settle(HostedLobby& hosted, const Player& player) {
        return run(hosted, [&] {
            return player.client().step() == lobby::Step::LOBBY || player.client().step() == lobby::Step::ENDED;
        });
    }

    // Some frames more, for what must not happen to have its time.
    void run_on(HostedLobby& hosted) {
        constexpr int FRAMES = 50;
        int frames = 0;
        REQUIRE(run(hosted, [&] { return ++frames > FRAMES; }));
    }
};

// A WORMHEAD player on a connection of its own, moved on only by a frame of
// its own: between two of them its game reads and answers nothing.
struct WormheadPlayer {
    TcpStream peer;
    lobby::Client client;
    bool connected = false;

    WormheadPlayer(std::string_view nick, const Hosting& hosting)
        : peer(std::string(THIS_MACHINE), hosting.game_port)
        , client({.nick = std::string(nick),
                  .game_id = std::string(wh::protocol::lan::GAME_ID),
                  .password = std::nullopt,
                  .flag = 1,
                  .version = {},
                  .seed = 7,
                  .plays_wormhead_rules = [](std::span<const std::uint8_t>) { return true; }},
                 hosting.schemes, hosting.now) {}

    void frame(std::int64_t now) {
        if (peer.update() == wh::network::StreamState::OPEN && !connected) {
            connected = true;
            client.connected(now);
        }
        if (const std::vector<std::uint8_t> bytes = peer.take_received(); !bytes.empty()) {
            client.received(bytes, now);
        }
        client.tick(now);
        if (const std::vector<std::uint8_t> bytes = client.take_outgoing(); !bytes.empty()) {
            peer.send(bytes);
        }
    }
};

// The game's lobby, which is open by now.
lobby::Host& open_lobby(HostedLobby& hosted) {
    lobby::Host* const host = hosted.lobby();
    REQUIRE(host != nullptr);
    return *host;
}

// A team of the host's store, by its name alone.
lobby::StoredTeam stored_team(std::string_view name) {
    lobby::StoredTeam team{};
    team[lobby::stored::IN_USE] = 1;
    std::ranges::transform(name, team.begin() + lobby::stored::NAME,
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
    return team;
}

// The address the lobby keeps for a row's player.
std::uint32_t address_of(const lobby::PlayerRow& row) {
    return lobby::decode_version_info(std::span(row).subspan(lobby::row::BLOB, lobby::VERSION_BLOB_SIZE)).address;
}

}  // namespace

TEST_CASE("a player who connects to the game is taken into its lobby, and both see the same rows", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    CHECK(hosted.lobby() == nullptr);

    Player& player = hosting.join("Ewa", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, player));
    REQUIRE(player.client().step() == lobby::Step::LOBBY);
    const lobby::Host* host = hosted.lobby();
    REQUIRE(host != nullptr);
    CHECK(host->player_count() == 2);
    CHECK(player.client().own_row() == 1);
    CHECK(lobby::row_text(host->rows()[0], lobby::row::NICK) == "Ola");
    CHECK(lobby::row_text(host->rows()[1], lobby::row::NICK) == "Ewa");
    REQUIRE(hosting.run(hosted, [&] { return player.client().rows() == host->rows(); }));
    CHECK(player.client().scheme_builtin() == 5);
    CHECK(player.client().map_ready());

    // The lobby has the address the connection came from, as WA.exe's does.
    CHECK(address_of(host->rows()[1]) == THIS_MACHINE_IN_LOBBY);
}

TEST_CASE("the lobby's players are its rows: the host's first, each nick in UTF-8, and who is ready", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    CHECK(hosted.players().empty());

    // A nick with a letter of the code page, as WA.exe sends it.
    Player& zoe = hosting.join("Zo\xEB", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, zoe));
    REQUIRE(zoe.client().step() == lobby::Step::LOBBY);
    CHECK(hosted.players() == std::vector<LobbyPlayer>{{.nick = "Ola", .host = true, .ready = false},
                                                       {.nick = "Zo\u00eb", .host = false, .ready = false}});

    lobby::Host& host = open_lobby(hosted);
    REQUIRE(host.bring_team(0, stored_team("Robaki")));
    host.press_ready();
    CHECK(hosted.players().front() == LobbyPlayer{.nick = "Ola", .host = true, .ready = true});

    hosted.close();
    CHECK(hosted.players().empty());
}

TEST_CASE("the host's ready switch turns over once a team is in, and every player is told", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    CHECK_FALSE(hosted.press_ready());

    Player& player = hosting.join("Ewa", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, player));
    REQUIRE(player.client().step() == lobby::Step::LOBBY);
    lobby::Host& host = open_lobby(hosted);
    // With no team in, WA.exe's button does nothing.
    CHECK_FALSE(hosted.press_ready());
    CHECK_FALSE(hosted.players().front().ready);

    REQUIRE(host.bring_team(0, stored_team("Robaki")));
    CHECK(hosted.press_ready());
    CHECK(hosted.players().front().ready);
    REQUIRE(hosting.run(hosted, [&] { return player.client().rows()[0][lobby::row::READY] != 0; }));

    CHECK(hosted.press_ready());
    CHECK_FALSE(hosted.players().front().ready);
    REQUIRE(hosting.run(hosted, [&] { return player.client().rows()[0][lobby::row::READY] == 0; }));

    hosted.close();
    CHECK_FALSE(hosted.press_ready());
}

TEST_CASE("START waits for a team and for every player to be ready, and starts once they are", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    CHECK(hosted.start_state() == LobbyStart{});
    CHECK_FALSE(hosted.start(1));

    Player& player = hosting.join("Ewa", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, player));
    REQUIRE(player.client().step() == lobby::Step::LOBBY);
    lobby::Host& host = open_lobby(hosted);
    CHECK(hosted.start_state() == LobbyStart{});

    REQUIRE(host.bring_team(0, stored_team("Robaki")));
    CHECK(hosted.start_state() == LobbyStart{.teams = true,
                                             .ready = false,
                                             .unplayable = {},
                                             .version_conflict = false,
                                             .several_teams = {},
                                             .rules_unanswered = {},
                                             .startable = false});
    CHECK_FALSE(hosted.start(1));

    REQUIRE(hosted.press_ready());
    REQUIRE(hosting.run(hosted, [&] { return player.client().can_press_ready(); }));
    REQUIRE(player.client().press_ready());
    REQUIRE(hosting.run(hosted, [&] { return hosted.start_state().ready; }));
    CHECK(hosted.start_state().startable);
    CHECK_FALSE(hosted.started());

    constexpr std::uint32_t SEED = 0x8000'0001;
    CHECK(hosted.start(SEED));
    CHECK(hosted.started());
    CHECK(hosted.game().status() == HostedStatus::STARTED);
    // Once started, nothing more starts.
    CHECK(hosted.start_state() == LobbyStart{});
    CHECK_FALSE(hosted.start(SEED));
    CHECK_FALSE(hosted.press_ready());
    // Nor is a player sent away once the round is on its way.
    CHECK_FALSE(hosted.kick("Ewa"));
    REQUIRE(hosting.run(hosted, [&] { return player.client().end() == lobby::End::STARTED; }));
    REQUIRE(player.client().start().has_value());
    CHECK(static_cast<std::uint32_t>(player.client().start().value().seed) == SEED);
}

TEST_CASE("the host alone with a team in can start, ready or not, as WA.exe's lobby lets it", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    REQUIRE(hosting.run(hosted, [&] { return hosted.lobby() != nullptr; }));
    lobby::Host& host = open_lobby(hosted);
    REQUIRE(host.bring_team(0, stored_team("Robaki")));
    CHECK_FALSE(hosted.players().front().ready);
    CHECK(hosted.start_state().startable);
    CHECK(hosted.start(1));
}

TEST_CASE("START names the players whose game can't play the map or the scheme", "[wormnet]") {
    Hosting hosting;
    HostedLobbyOptions options = hosting.local_game();
    const bool map = GENERATE(false, true);
    // Newer than any player: nobody can play it.
    constexpr std::int32_t FUTURE_VERSION = 9999;
    (map ? options.lobby.map.oldest_version : options.lobby.scheme.oldest_version) = FUTURE_VERSION;
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);

    // A nick with a letter of the code page, as WA.exe sends it.
    Player& player = hosting.join("Zo\xEB", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, player));
    REQUIRE(player.client().step() == lobby::Step::LOBBY);
    lobby::Host& host = open_lobby(hosted);
    REQUIRE(host.bring_team(0, stored_team("Robaki")));
    REQUIRE(hosted.press_ready());
    REQUIRE(hosting.run(hosted, [&] { return player.client().can_press_ready(); }));
    REQUIRE(player.client().press_ready());
    REQUIRE(hosting.run(hosted, [&] { return hosted.start_state().ready; }));

    const LobbyStart start = hosted.start_state();
    CHECK(start.unplayable == std::vector<UnplayablePlayer>{{.nick = "Zo\u00eb", .map = map, .scheme = !map}});
    CHECK_FALSE(start.startable);
    CHECK_FALSE(hosted.start(1));
}

TEST_CASE("START is off for a player of 3.6.28.22 with an older one, as WA.exe's lobby won't start them", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    REQUIRE(hosting.run(hosted, [&] { return hosted.lobby() != nullptr; }));
    lobby::Host& host = open_lobby(hosted);
    REQUIRE(host.bring_team(0, stored_team("Robaki")));

    // The first version of the conflict, and one before it.
    constexpr std::array<std::pair<std::string_view, std::uint32_t>, 2> PLAYERS{{{"New", 80U}, {"Old", 70U}}};
    std::vector<std::unique_ptr<TcpStream>> streams;
    for (const auto& [nick, version] : PLAYERS) {
        lobby::JoinBlock block{};
        block[0] = FIRST_VERSION_BASE + version;
        block[1] = block[0];
        block[2] = THIRD_VERSION_BASE + version;
        streams.push_back(std::make_unique<TcpStream>(std::string(THIS_MACHINE), hosting.game_port));
        streams.back()->send(wh::protocol::test::framed(lobby::join_request(nick, "", block)));
        streams.back()->send(wh::protocol::test::framed(lobby::player_info({.nick = std::string(nick),
                                                                            .blob = lobby::encode_version_info({}),
                                                                            .flag = 1,
                                                                            .league = "",
                                                                            .league_byte = 0})));
    }
    const auto row_of = [&](std::string_view nick) {
        const auto& rows = host.rows();
        const auto found = std::ranges::find_if(
            rows, [&](const lobby::PlayerRow& row) { return lobby::row_text(row, lobby::row::NICK) == nick; });
        return found == rows.end() ? -1 : static_cast<std::int32_t>(found - rows.begin());
    };
    const auto frame_all = [&] {
        for (const std::unique_ptr<TcpStream>& stream : streams) {
            stream->update();
            static_cast<void>(stream->take_received());
        }
    };
    REQUIRE(hosting.run(hosted, [&] {
        frame_all();
        return row_of("New") > 0 && row_of("Old") > 0;
    }));

    REQUIRE(hosted.press_ready());
    for (std::size_t player = 0; player < PLAYERS.size(); ++player) {
        streams.at(player)->send(
            wh::protocol::test::framed(lobby::ready_flag({.ready = 1, .row = row_of(PLAYERS.at(player).first)})));
    }
    REQUIRE(hosting.run(hosted, [&] {
        frame_all();
        return hosted.start_state().ready;
    }));

    const LobbyStart start = hosted.start_state();
    CHECK(start.version_conflict);
    CHECK_FALSE(start.startable);
    CHECK_FALSE(hosted.start(1));
}

TEST_CASE("the host brings its saved teams into the lobby's first free slot, and learns where each is listed",
          "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    // Before the game opens, nothing goes in.
    CHECK_FALSE(hosted.bring_team(0, stored_team("Robaki")).has_value());

    Player& player = hosting.join("Ewa", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, player));
    REQUIRE(player.client().step() == lobby::Step::LOBBY);
    REQUIRE(player.client().bring_team(0, stored_team("Glisty")));
    REQUIRE(hosting.run(hosted, [&] { return hosted.teams().size() == 1; }));

    // The player's team first: the host's are listed after it.
    CHECK(hosted.bring_team(3, stored_team("Robaki")) == std::size_t{1});
    CHECK(hosted.bring_team(4, stored_team("Krety")) == std::size_t{2});
    REQUIRE(hosting.run(hosted, [&] { return player.client().teams().size() == 3; }));
    CHECK(lobby::team_text(player.client().teams()[1].data, lobby::team::NAME) == "Robaki");

    // One of a name in the lobby stays out, the player's too, and a computer
    // team, as WA.exe's host keeps them out, and a place no team file has.
    CHECK_FALSE(hosted.bring_team(5, stored_team("Glisty")).has_value());
    lobby::StoredTeam computer = stored_team("CPU 1");
    computer[lobby::stored::CPU_LEVEL] = 2;
    CHECK_FALSE(hosted.bring_team(6, computer).has_value());
    constexpr std::size_t PAST_THE_FILE = 256;
    CHECK_FALSE(hosted.bring_team(PAST_THE_FILE, stored_team("Pedraki")).has_value());
    CHECK(hosted.teams().size() == 3);

    // The player's team taken back, the next one takes its slot, the first.
    REQUIRE(player.take_back_team());
    REQUIRE(hosting.run(hosted, [&] { return hosted.teams().size() == 2; }));
    CHECK(hosted.bring_team(7, stored_team("Pedraki")) == std::size_t{0});
    CHECK(hosted.teams().front().name == "Pedraki");

    // Six fill the lobby.
    CHECK(hosted.bring_team(8, stored_team("Mrowki")) == std::size_t{3});
    CHECK(hosted.bring_team(8, stored_team("Slimaki")) == std::size_t{4});
    CHECK(hosted.bring_team(8, stored_team("Zuki")) == std::size_t{5});
    CHECK_FALSE(hosted.bring_team(9, stored_team("Osy")).has_value());
    CHECK(hosted.teams().size() == 6);

    hosted.close();
    CHECK_FALSE(hosted.bring_team(0, stored_team("Osy")).has_value());
}

TEST_CASE("the host steps any team's colour, worms and handicap and takes any team out, and the players see it",
          "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    // Before the game opens, there is no team to change.
    CHECK_FALSE(hosted.step_colour(0, 1));
    CHECK_FALSE(hosted.step_worms(0, 1));
    CHECK_FALSE(hosted.step_handicap(0, 1));
    CHECK_FALSE(hosted.take_out_team(0));

    Player& player = hosting.join("Ewa", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, player));
    REQUIRE(player.client().step() == lobby::Step::LOBBY);
    REQUIRE(player.client().bring_team(0, stored_team("Glisty")));
    REQUIRE(hosting.run(hosted, [&] { return hosted.teams().size() == 1; }));
    const LobbyTeamRow brought = hosted.teams().front();
    // A free slot has nothing to change.
    const std::size_t free_slot = brought.slot + 1;
    CHECK_FALSE(hosted.step_colour(free_slot, 1));
    CHECK_FALSE(hosted.step_worms(free_slot, 1));
    CHECK_FALSE(hosted.step_handicap(free_slot, 1));
    CHECK_FALSE(hosted.take_out_team(free_slot));

    // The player's team, which the player sees change.
    CHECK(hosted.step_colour(brought.slot, 1));
    CHECK(hosted.step_worms(brought.slot, 1));
    CHECK(hosted.step_handicap(brought.slot, -1));
    const LobbyTeamRow stepped = hosted.teams().front();
    CHECK(stepped.colour == brought.colour + 1);
    CHECK(stepped.worms == brought.worms + 1);
    CHECK(stepped.handicap == -1);
    REQUIRE(hosting.run(hosted, [&] {
        const std::vector<lobby::LobbyTeam> teams = player.client().teams();
        return !teams.empty() && teams[0].data[lobby::team::COLOUR] == stepped.colour &&
               teams[0].data[lobby::team::WORMS] == stepped.worms &&
               static_cast<std::int8_t>(teams[0].data[lobby::team::HANDICAP]) == stepped.handicap;
    }));

    // The colour and the handicap go round.
    CHECK(hosted.step_colour(brought.slot, -1));
    CHECK(hosted.step_colour(brought.slot, -1));
    CHECK(hosted.step_handicap(brought.slot, -1));
    CHECK(hosted.teams().front().colour == (brought.colour == 0 ? LAST_COLOUR : brought.colour - 1));
    CHECK(hosted.teams().front().handicap == 1);
    // The worms stop at their ends, where a step changes nothing.
    while (hosted.teams().front().worms < MOST_WORMS) {
        REQUIRE(hosted.step_worms(brought.slot, 1));
    }
    CHECK_FALSE(hosted.step_worms(brought.slot, 1));
    while (hosted.teams().front().worms > FEWEST_WORMS) {
        REQUIRE(hosted.step_worms(brought.slot, -1));
    }
    CHECK_FALSE(hosted.step_worms(brought.slot, -1));
    CHECK(hosted.teams().front().worms == FEWEST_WORMS);

    // Out, which the player sees; then there is none to take out.
    CHECK(hosted.take_out_team(brought.slot));
    CHECK(hosted.teams().empty());
    REQUIRE(hosting.run(hosted, [&] { return player.client().teams().empty(); }));
    CHECK_FALSE(hosted.take_out_team(brought.slot));
    CHECK_FALSE(hosted.step_colour(brought.slot, 1));

    hosted.close();
    CHECK_FALSE(hosted.step_colour(brought.slot, 1));
    CHECK_FALSE(hosted.take_out_team(brought.slot));
}

TEST_CASE("once the game started, the host brings, changes and takes out no team", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    REQUIRE(hosting.run(hosted, [&] { return hosted.lobby() != nullptr; }));
    REQUIRE(hosted.bring_team(0, stored_team("Robaki")) == std::size_t{0});
    const std::vector<LobbyTeamRow> teams = hosted.teams();
    const std::size_t slot = teams.front().slot;
    REQUIRE(hosted.start(1));

    CHECK_FALSE(hosted.bring_team(1, stored_team("Krety")).has_value());
    CHECK_FALSE(hosted.step_colour(slot, 1));
    CHECK_FALSE(hosted.step_worms(slot, 1));
    CHECK_FALSE(hosted.step_handicap(slot, 1));
    CHECK_FALSE(hosted.take_out_team(slot));
    CHECK(hosted.teams() == teams);
}

TEST_CASE("the lobby's teams name their owners, and its chat lines who said them and how, in UTF-8", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    CHECK(hosted.teams().empty());
    CHECK(hosted.chat().empty());

    // Names and lines with letters of the code page, as WA.exe sends them.
    Player& zoe = hosting.join("Zo\xEB", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, zoe));
    lobby::Host& host = open_lobby(hosted);
    REQUIRE(host.bring_team(0, stored_team("Robaki")));
    REQUIRE(zoe.client().bring_team(0, stored_team("Caf\xE9")));
    REQUIRE(hosting.run(hosted, [&] { return hosted.teams().size() == 2; }));
    const lobby::LobbyTeam theirs = host.teams().back();
    host.step_colour(theirs.slot, 1, true);
    host.step_worms(theirs.slot, 1);
    host.step_handicap(theirs.slot, 1, true);

    const std::vector<LobbyTeamRow> teams = hosted.teams();
    REQUIRE(teams.size() == 2);
    CHECK(teams.front().name == "Robaki");
    CHECK(teams.front().owner == "Ola");
    CHECK(teams.front().slot == host.teams().front().slot);
    const lobby::TeamData data = host.teams().back().data;
    CHECK(teams.back() == LobbyTeamRow{.name = "Caf\u00e9",
                                       .owner = "Zo\u00eb",
                                       .colour = data[lobby::team::COLOUR],
                                       .worms = data[lobby::team::WORMS],
                                       .handicap = 1,
                                       .slot = theirs.slot});
    CHECK(teams.back().colour != theirs.data[lobby::team::COLOUR]);
    CHECK(teams.back().worms == theirs.data[lobby::team::WORMS] + 1);

    host.say("GLB:Ola:ALL:hello");
    zoe.say("GLB:Zo\xEB:ALL:\xE9t\xE9");
    zoe.say("SYS:Zo\xEB:ALL:Zo\xEB waves");
    zoe.say("PRV:Zo\xEB:Ola:psst");
    REQUIRE(hosting.run(hosted, [&] { return hosted.chat().size() == 4; }));
    CHECK(hosted.chat() == std::vector<LobbyChatLine>{
                               {.kind = ChatKind::EVERYONE, .from = "Ola", .to = "", .text = "hello"},
                               {.kind = ChatKind::EVERYONE, .from = "Zo\u00eb", .to = "", .text = "\u00e9t\u00e9"},
                               {.kind = ChatKind::ACTION, .from = "Zo\u00eb", .to = "", .text = "Zo\u00eb waves"},
                               {.kind = ChatKind::PRIVATE, .from = "Zo\u00eb", .to = "", .text = "psst"},
                           });

    hosted.close();
    CHECK(hosted.teams().empty());
    CHECK(hosted.chat().empty());
}

TEST_CASE("the lobby's scheme and map are its own while it is open, and the ones it opens on before and after",
          "[wormnet]") {
    Hosting hosting;
    HostedLobbyOptions options = hosting.local_game();
    // A name with a letter of the code page, as the lobby sends it.
    options.lobby.map.named = lobby::named_map("B\xF3r", false);
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);
    CHECK(hosted.scheme().builtin == 5);
    CHECK(hosted.map_name() == "B\u00f3r");

    REQUIRE(hosting.run(hosted, [&] { return hosted.lobby() != nullptr; }));
    lobby::Host& host = open_lobby(hosted);
    REQUIRE(host.set_scheme({.builtin = 7, .modified = true, .body = {}}));
    CHECK(hosted.scheme().builtin == 7);
    CHECK(hosted.scheme().modified);
    host.set_map({.named = lobby::named_map("Tech", true), .file = {}, .oldest_version = -1, .fallback = {}});
    CHECK(hosted.map_name() == "Tech");
    // A map file has no name.
    host.set_map({.named = std::nullopt, .file = {1, 2, 3}, .oldest_version = -1, .fallback = {}});
    CHECK(hosted.map_name().empty());

    hosted.close();
    CHECK(hosted.scheme().builtin == 5);
    CHECK_FALSE(hosted.scheme().modified);
    CHECK(hosted.map_name() == "B\u00f3r");
}

TEST_CASE("the host's chat box says a line to every player, from its row's nick, in the players' code page",
          "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    // Before the game opens, nobody hears it.
    hosted.say("too soon");

    Player& zoe = hosting.join("Zo\xEB", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, zoe));
    hosted.say("Caf\u00e9 at 8: who's in?");
    hosted.say("/me waves");
    hosted.say("/msg Zo\u00eb psst");
    // Split as WA.exe splits it, a second space names nobody: the host's
    // screen shows the line as sent to the nick typed, none.
    hosted.say("/msg  Zo\u00eb hi");
    // A command only the host's screen answers, and an empty line, send nothing.
    hosted.say("/time");
    hosted.say("");
    // The box takes 500 bytes.
    hosted.say(std::string(lobby::CHAT_BOX_LENGTH + 1, 'x'));
    REQUIRE(hosting.run(hosted, [&] { return zoe.client().chat().size() == 5; }));
    const auto heard = [&](std::size_t at) {
        const lobby::ChatLine& line = zoe.client().chat().at(at);
        return std::format("{}:{}:{}:{}", line.type, line.from, line.to, line.text);
    };
    CHECK(heard(0) == "GLB:Ola:ALL:Caf\xE9 at 8: who's in?");
    CHECK(heard(1) == "SYS:Ola:ALL:Ola waves");
    CHECK(heard(2) == "PRV:Ola:Zo\xEB:psst");
    CHECK(heard(3) == "PRV:Ola::Zo\xEB hi");
    CHECK(heard(4) == "GLB:Ola:ALL:" + std::string(lobby::CHAT_BOX_LENGTH, 'x'));
    CHECK(hosted.chat() ==
          std::vector<LobbyChatLine>{
              {.kind = ChatKind::EVERYONE, .from = "Ola", .to = "", .text = "Caf\u00e9 at 8: who's in?"},
              {.kind = ChatKind::ACTION, .from = "Ola", .to = "", .text = "Ola waves"},
              {.kind = ChatKind::SENT_PRIVATE, .from = "Ola", .to = "Zo\u00eb", .text = "psst"},
              {.kind = ChatKind::SENT_PRIVATE, .from = "Ola", .to = "", .text = "Zo\u00eb hi"},
              {.kind = ChatKind::EVERYONE, .from = "Ola", .to = "", .text = std::string(lobby::CHAT_BOX_LENGTH, 'x')},
          });

    // Nor after the host leaves.
    hosted.close();
    hosted.say("too late");
    CHECK(hosted.chat().empty());
}

TEST_CASE("the lobby names its host by the nick the lists show", "[wormnet]") {
    Hosting hosting;
    HostedLobbyOptions options = hosting.wormnet_game();
    options.game.player = "Ola Nowak!";
    options.lobby.nick = "Someone else";
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);
    REQUIRE(hosting.run(hosted, [&] { return hosted.lobby() != nullptr; }));

    CHECK(hosted.game().nick() == "OlaNowak");
    REQUIRE_FALSE(hosting.wormnet.game_asked.empty());
    CHECK(hosting.wormnet.game_asked.front().contains("&Nick=OlaNowak&"));
    CHECK(lobby::row_text(open_lobby(hosted).rows()[0], lobby::row::NICK) == "OlaNowak");
}

TEST_CASE("a game on WormNET opens its lobby once it is listed, and a join must name its id", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.wormnet_game(), hosting.schemes, hosting.now);
    REQUIRE(hosting.run(hosted, [&] { return hosted.game().status() == HostedStatus::LISTING; }));
    CHECK(hosted.lobby() == nullptr);
    REQUIRE(hosting.run(hosted, [&] { return hosted.game().status() == HostedStatus::OPEN; }));
    const lobby::Host& host = open_lobby(hosted);

    // Through the proxy, as a player on WormNET comes.
    Player& player = hosting.join("Ewa", GAME_ID, hosting.proxy.game_port());
    REQUIRE(hosting.settle(hosted, player));
    CHECK(player.client().step() == lobby::Step::LOBBY);
    CHECK(address_of(host.rows()[1]) == THIS_MACHINE_IN_LOBBY);

    // The local network's id is not this game's.
    Player& lost = hosting.join("Lost", wh::protocol::lan::GAME_ID, hosting.proxy.game_port());
    REQUIRE(hosting.settle(hosted, lost));
    CHECK(lost.client().end() == lobby::End::WRONG_GAME_ID);
    CHECK(host.player_count() == 2);
    CHECK(hosted.take_refused() ==
          std::vector<LobbyRefusal>{
              {.nick = "Lost", .address = std::string(THIS_MACHINE), .refusal = lobby::Refusal::WRONG_GAME_ID}});
}

TEST_CASE("an old join that names no game is let in on the local network alone", "[wormnet]") {
    Hosting hosting;
    const bool on_wormnet = GENERATE(false, true);
    HostedLobby hosted(on_wormnet ? hosting.wormnet_game() : hosting.local_game(), hosting.schemes, hosting.now);
    REQUIRE(hosting.run(hosted, [&] { return hosted.lobby() != nullptr; }));

    lobby::JoinBlock block{};
    block[0] = FIRST_VERSION_BASE + UNNAMED_VERSION;
    block[1] = block[0];
    block[2] = THIRD_VERSION_BASE + UNNAMED_VERSION;
    TcpStream old(std::string(THIS_MACHINE), hosting.game_port);
    old.send(wh::protocol::test::framed(lobby::join_request("Old", "", block)));
    std::vector<std::uint8_t> answer;
    REQUIRE(hosting.run(hosted, [&] {
        old.update();
        const std::vector<std::uint8_t> more = old.take_received();
        answer.insert(answer.end(), more.begin(), more.end());
        return !wh::protocol::test::messages_of(answer).empty();
    }));
    const bool refused = wh::protocol::test::messages_of(answer).front() == lobby::bare(lobby::Opcode::WRONG_GAME_ID);
    CHECK(refused == on_wormnet);
}

TEST_CASE("the lobby's pass runs every 10 ms, as WA.exe's timer does, however often the frames come", "[wormnet]") {
    Hosting hosting;
    HostedLobbyOptions options = hosting.local_game();
    options.lobby.map.named.reset();
    // More pieces than the passes of the frames below.
    constexpr std::size_t PIECES = 30;
    const std::vector<std::uint8_t> file(PIECES * lobby::MAP_PIECE_SIZE, 7);
    options.lobby.map.file = file;
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);
    Player& player = hosting.join("Ewa", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.run(hosted, [&] {
        const lobby::Host* const host = hosted.lobby();
        return host != nullptr && host->map_pending(0);
    }));

    // 100 frames a millisecond apart: 11 passes at most, a piece each.
    constexpr int FRAMES = 100;
    int frames = 0;
    REQUIRE(hosting.run(hosted, [&] { return ++frames == FRAMES; }, 1));
    CHECK(open_lobby(hosted).map_pending(0));
    REQUIRE(hosting.run(hosted, [&] { return player.client().map().file == file; }));
}

TEST_CASE("START refuses a player with several teams while simultaneous turns play one team each", "[wormnet]") {
    const auto rules_with = [](wh::assets::WormheadTurnMode turns) {
        wh::assets::WormheadRules rules;
        rules.turn_mode = turns;
        const auto block = wh::assets::write_wormhead_rules(rules);
        REQUIRE(block.has_value());
        return *block;
    };
    const std::vector<std::uint8_t> simultaneous = rules_with(wh::assets::WormheadTurnMode::SIMULTANEOUS);

    Hosting hosting;
    HostedLobbyOptions options = hosting.local_game();
    options.lobby.wormhead_rules = simultaneous;
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);
    REQUIRE(hosting.run(hosted, [&] { return hosted.lobby() != nullptr; }));
    lobby::Host& host = open_lobby(hosted);

    // One team each is what a round plays: the host alone may start.
    REQUIRE(host.bring_team(0, stored_team("Robaki")));
    CHECK(hosted.start_state().several_teams.empty());
    CHECK(hosted.start_state().startable);

    REQUIRE(host.bring_team(1, stored_team("Glisty")));
    CHECK(hosted.start_state() == LobbyStart{.teams = true,
                                             .ready = true,
                                             .unplayable = {},
                                             .version_conflict = false,
                                             .several_teams = {"Ola"},
                                             .rules_unanswered = {},
                                             .startable = false});
    CHECK_FALSE(hosted.start(1));
    CHECK_FALSE(hosted.started());
    CHECK(hosted.game().status() == HostedStatus::OPEN);

    // Turns one after another play every team, and so do rules that are not
    // read: nothing in them asks for simultaneous turns.
    REQUIRE(hosted.set_wormhead_rules(rules_with(wh::assets::WormheadTurnMode::SEQUENTIAL)));
    CHECK(hosted.start_state().several_teams.empty());
    CHECK(hosted.start_state().startable);
    REQUIRE(hosted.set_wormhead_rules({wh::assets::WORMHEAD_RULES_VERSION, 1}));
    CHECK(hosted.start_state().several_teams.empty());
    CHECK(hosted.start_state().startable);

    // With a team taken out, START starts the game.
    REQUIRE(hosted.set_wormhead_rules(simultaneous));
    CHECK(hosted.start_state().several_teams == std::vector<std::string>{"Ola"});
    REQUIRE(hosted.take_out_team(hosted.teams().back().slot));
    CHECK(hosted.start_state().several_teams.empty());
    CHECK(hosted.start(1));
    CHECK(hosted.started());
}

TEST_CASE("a silent WORMHEAD joiner gets WRONG_PROTOCOL at the greeting deadline", "[wormnet]") {
    Hosting hosting;
    HostedLobbyOptions options = hosting.local_game();
    const std::vector<std::uint8_t> rules{1, 2, 3};
    options.lobby.wormhead_rules = rules;
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);

    // A peer that joins with a valid request, reads the greeting and stays
    // silent: it never answers the greeting.
    lobby::RandGenerator random(7);
    const lobby::JoinBlock block = lobby::join_block(random);
    TcpStream peer(std::string(THIS_MACHINE), hosting.game_port);
    peer.send(wh::protocol::test::framed(lobby::join_request("Silent", wh::protocol::lan::GAME_ID, block)));

    std::vector<std::uint8_t> received;
    const auto take_peer = [&] {
        peer.update();
        const std::vector<std::uint8_t> more = peer.take_received();
        received.insert(received.end(), more.begin(), more.end());
    };
    const auto peer_frame = [&] {
        const std::int64_t at = hosting.now;
        hosting.frame(hosted);
        take_peer();
        return at;
    };

    std::optional<std::int64_t> greeting_at;
    REQUIRE(hosting.run(hosted, [&] {
        take_peer();
        const lobby::Host* const host = hosted.lobby();
        if (!greeting_at && host != nullptr && host->step(0) == lobby::SlotStep::GREETED) {
            greeting_at = hosting.now - FRAME;
        }
        return greeting_at.has_value() && !wh::protocol::test::messages_of(received).empty();
    }));
    REQUIRE(greeting_at.has_value());
    REQUIRE(open_lobby(hosted).step(0) == lobby::SlotStep::GREETED);
    {
        const auto messages = wh::protocol::test::messages_of(received);
        REQUIRE(messages.size() == 1);
        CHECK(messages.front() == lobby::wormhead_greeting(rules).value());
    }

    // Until five seconds after the greeting the host keeps waiting: no
    // refusal is sent and the connection stays open.
    const std::int64_t deadline = greeting_at.value() + lobby::GREETING_TIMEOUT;
    while (hosting.now < deadline) {
        const std::int64_t at = peer_frame();
        CHECK(at < deadline);
        CHECK(open_lobby(hosted).step(0) == lobby::SlotStep::GREETED);
        CHECK(peer.state() == wh::network::StreamState::OPEN);
        CHECK(wh::protocol::test::messages_of(received).size() == 1);
    }
    REQUIRE(hosting.now == deadline);

    // At five seconds HostedLobby::update() closes the slot with
    // WRONG_PROTOCOL, then ends the connection.
    const std::int64_t at_deadline = peer_frame();
    CHECK(at_deadline == deadline);
    {
        const auto messages = wh::protocol::test::messages_of(received);
        REQUIRE(messages.size() == 2);
        CHECK(messages.back() == lobby::bare(lobby::Opcode::WRONG_PROTOCOL));
    }
    for (int frames = 0; frames < 10 && peer.state() == wh::network::StreamState::OPEN; ++frames) {
        peer_frame();
    }
    CHECK(peer.state() == wh::network::StreamState::CLOSED);
    CHECK(wh::protocol::test::messages_of(received).size() == 2);
}

TEST_CASE("HostedLobby updates WORMHEAD rules for joined players and refuses WA lobbies", "[wormnet]") {
    const std::vector<std::uint8_t> initial{1};
    const std::vector<std::uint8_t> updated{1, 2, 3};

    SECTION("a WA compatibility lobby refuses rules updates") {
        Hosting hosting;
        HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
        CHECK_FALSE(hosted.set_wormhead_rules(updated));
        REQUIRE(hosting.run(hosted, [&] { return hosted.lobby() != nullptr; }));
        CHECK_FALSE(hosted.set_wormhead_rules(updated));
        CHECK(open_lobby(hosted).wormhead_rules().empty());
    }

    SECTION("a WORMHEAD lobby delivers updated rules and clears ready flags over loopback") {
        Hosting hosting;
        HostedLobbyOptions options = hosting.local_game();
        options.lobby.wormhead_rules = initial;
        HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);
        CHECK_FALSE(hosted.set_wormhead_rules(updated));

        WormheadPlayer player("Ewa", hosting);
        const lobby::Client& client = player.client;
        const auto pump = [&] {
            hosting.frame(hosted);
            player.frame(hosting.now);
        };
        REQUIRE(until([&] {
            pump();
            return client.step() == lobby::Step::LOBBY;
        }));
        CHECK(client.wormhead_rules() == initial);

        REQUIRE(open_lobby(hosted).bring_team(0, stored_team("Robaki")));
        REQUIRE(hosted.press_ready());
        REQUIRE(until([&] {
            pump();
            return client.rows()[0][lobby::row::READY] != 0;
        }));

        CHECK(hosted.set_wormhead_rules(updated));
        CHECK(open_lobby(hosted).wormhead_rules() == updated);
        CHECK(open_lobby(hosted).rows()[0][lobby::row::READY] == 0);
        REQUIRE(until([&] {
            pump();
            return client.wormhead_rules() == updated;
        }));
        CHECK(client.rows()[0][lobby::row::READY] == 0);

        hosted.close();
        CHECK_FALSE(hosted.set_wormhead_rules(initial));
    }
}

TEST_CASE("the host is told which player's game has not answered new WORMHEAD rules", "[wormnet]") {
    Hosting hosting;
    HostedLobbyOptions options = hosting.local_game();
    options.lobby.wormhead_rules = {1};
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);
    WormheadPlayer player("Ewa", hosting);
    REQUIRE(until([&] {
        hosting.frame(hosted);
        player.frame(hosting.now);
        return player.client.step() == lobby::Step::LOBBY;
    }));
    REQUIRE(open_lobby(hosted).bring_team(0, stored_team("Robaki")));
    CHECK(hosted.start_state().rules_unanswered.empty());

    // From here the player's game stands still: only the host has frames.
    hosting.frame(hosted, 0);
    REQUIRE(hosted.set_wormhead_rules({1, 2, 3}));
    hosting.frame(hosted, lobby::RULES_ANSWER_GRACE - 1);
    hosting.frame(hosted, 1);
    CHECK(hosted.start_state().rules_unanswered.empty());

    hosting.frame(hosted);
    CHECK(hosted.start_state() == LobbyStart{.teams = true,
                                             .ready = false,
                                             .unplayable = {},
                                             .version_conflict = false,
                                             .several_teams = {},
                                             .rules_unanswered = {"Ewa"},
                                             .startable = false});
    CHECK_FALSE(hosted.start(1));

    // Its game moves again and answers: nobody is named any more.
    REQUIRE(until([&] {
        hosting.frame(hosted);
        player.frame(hosting.now);
        return hosted.start_state().rules_unanswered.empty();
    }));
    CHECK(player.client.wormhead_rules() == std::vector<std::uint8_t>{1, 2, 3});
}

TEST_CASE("a lobby with a password is listed as one, and every player is asked for it", "[wormnet]") {
    Hosting hosting;
    HostedLobbyOptions options = hosting.wormnet_game();
    options.lobby.password = "secret";
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);
    REQUIRE(hosting.run(hosted, [&] { return hosted.lobby() != nullptr; }));
    REQUIRE_FALSE(hosting.wormnet.game_asked.empty());
    CHECK(hosting.wormnet.game_asked.front().contains("&Pwd=1&"));

    Player& guessing = hosting.join("Guess", GAME_ID, hosting.proxy.game_port(), "open sesame");
    REQUIRE(hosting.settle(hosted, guessing));
    CHECK(guessing.client().end() == lobby::End::WRONG_PASSWORD);

    Player& knowing = hosting.join("Knows", GAME_ID, hosting.proxy.game_port(), "secret");
    REQUIRE(hosting.settle(hosted, knowing));
    CHECK(knowing.client().step() == lobby::Step::LOBBY);
}

TEST_CASE("a password typed with a letter of the code page is asked as WA.exe's players send it", "[wormnet]") {
    Hosting hosting;
    HostedLobbyOptions options = hosting.local_game();
    options.lobby.password = "Caf\u00e9";
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);

    // The UTF-8 bytes are not the password: the code page's one byte is.
    Player& typed = hosting.join("Typed", wh::protocol::lan::GAME_ID, hosting.game_port, "Caf\u00e9");
    REQUIRE(hosting.settle(hosted, typed));
    CHECK(typed.client().end() == lobby::End::WRONG_PASSWORD);

    Player& sent = hosting.join("Sent", wh::protocol::lan::GAME_ID, hosting.game_port, "Caf\xE9");
    REQUIRE(hosting.settle(hosted, sent));
    CHECK(sent.client().step() == lobby::Step::LOBBY);
}

TEST_CASE("the players the lobby turns away are named in UTF-8, with the address they came from and why", "[wormnet]") {
    Hosting hosting;
    HostedLobbyOptions options = hosting.local_game();
    options.lobby.password = "secret";
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);
    CHECK(hosted.take_refused().empty());

    // The host's own nick is in the lobby; a nick with a letter of the code
    // page, as WA.exe sends it, guesses the password.
    Player& same = hosting.join("Ola", wh::protocol::lan::GAME_ID, hosting.game_port, "secret");
    REQUIRE(hosting.settle(hosted, same));
    CHECK(same.client().end() == lobby::End::NICK_REFUSED);
    Player& zoe = hosting.join("Zo\xEB", wh::protocol::lan::GAME_ID, hosting.game_port, "open sesame");
    REQUIRE(hosting.settle(hosted, zoe));
    CHECK(zoe.client().end() == lobby::End::WRONG_PASSWORD);

    const std::string address(THIS_MACHINE);
    CHECK(
        hosted.take_refused() ==
        std::vector<LobbyRefusal>{{.nick = "Ola", .address = address, .refusal = lobby::Refusal::NICK_TAKEN},
                                  {.nick = "Zo\u00eb", .address = address, .refusal = lobby::Refusal::WRONG_PASSWORD}});
    CHECK(hosted.take_refused().empty());
    CHECK(open_lobby(hosted).player_count() == 1);
}

TEST_CASE("a lobby with no password lists its game as one that asks none", "[wormnet]") {
    Hosting hosting;
    HostedLobbyOptions options = hosting.wormnet_game();
    // Whatever the game's own options said: the lobby's are the ones asked.
    options.game.password = true;
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);
    REQUIRE(hosting.run(hosted, [&] { return hosted.lobby() != nullptr; }));
    REQUIRE_FALSE(hosting.wormnet.game_asked.empty());
    CHECK_FALSE(hosting.wormnet.game_asked.front().contains("&Pwd="));
}

TEST_CASE("the host's words reach its players, and a player sent away is told and let go", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    Player& ewa = hosting.join("Ewa", wh::protocol::lan::GAME_ID, hosting.game_port);
    Player& jan = hosting.join("Jan", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, ewa));
    REQUIRE(hosting.settle(hosted, jan));
    lobby::Host& host = open_lobby(hosted);
    CHECK(host.player_count() == 3);

    host.say("GLB:Ola:ALL:welcome");
    REQUIRE(hosting.run(hosted, [&] { return !ewa.client().chat().empty() && !jan.client().chat().empty(); }));
    CHECK(ewa.client().chat().back().text == "welcome");

    // The word goes out before the connection ends.
    host.kick(static_cast<std::size_t>(jan.client().own_row()));
    REQUIRE(hosting.run(hosted, [&] { return jan.gone(); }));
    CHECK(jan.client().end() == lobby::End::GAME_CLOSED);
    REQUIRE(hosting.run(hosted, [&] { return ewa.client().player_count() == 2; }));
    CHECK(host.player_count() == 2);
}

TEST_CASE("the host sends a player away by its nick, though not itself, and every ready flag clears", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    // No lobby yet: nobody to send away.
    CHECK_FALSE(hosted.kick("Ewa"));
    Player& ewa = hosting.join("Ewa", wh::protocol::lan::GAME_ID, hosting.game_port);
    Player& jan = hosting.join("Jan", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, ewa));
    REQUIRE(hosting.settle(hosted, jan));
    lobby::Host& host = open_lobby(hosted);
    REQUIRE(host.bring_team(0, stored_team("Robaki")));
    REQUIRE(hosted.press_ready());
    REQUIRE(hosted.players().front().ready);

    CHECK_FALSE(hosted.kick("Ola"));
    CHECK_FALSE(hosted.kick("Nobody"));
    CHECK_FALSE(hosted.kick("jan"));
    CHECK(hosted.players().front().ready);
    CHECK(host.player_count() == 3);

    CHECK(hosted.kick("Jan"));
    CHECK_FALSE(hosted.players().front().ready);
    REQUIRE(hosting.run(hosted, [&] { return jan.gone(); }));
    CHECK(jan.client().end() == lobby::End::GAME_CLOSED);
    REQUIRE(hosting.run(hosted, [&] { return ewa.client().player_count() == 2; }));
    CHECK(ewa.client().end() == lobby::End::NONE);
    CHECK(host.player_count() == 2);
}

TEST_CASE("a player sent away is told after all that was sent to it, though it stopped reading", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    Player& ewa = hosting.join("Ewa", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, ewa));
    lobby::Host& host = open_lobby(hosted);
    const auto row = static_cast<std::size_t>(ewa.client().own_row());

    // A line a frame, more than the connection holds, so the most of it is
    // still the host's as the player is sent away, even on a system that
    // takes a whole send while its buffers have room.
    ewa.hold(true);
    const std::string line = "PRV:Ola:Ewa:" + std::string(LONG_LINE, 'x');
    for (std::size_t sent = 0; sent < FILLING; sent += line.size()) {
        host.say_to(row, line);
        REQUIRE(hosting.run(hosted, [] { return true; }));
    }
    host.kick(row);
    hosting.run_on(hosted);
    CHECK(host.player_count() == 1);

    ewa.hold(false);
    REQUIRE(hosting.run_frames(hosted, [&] { return ewa.gone(); }, DRAIN_FRAMES));
    CHECK(ewa.client().end() == lobby::End::GAME_CLOSED);
    REQUIRE_FALSE(ewa.client().chat().empty());
    CHECK(ewa.client().chat().back().text.size() == LONG_LINE);
}

TEST_CASE("a player who leaves is taken out of the lobby, and the next one takes the seat", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    Player& ewa = hosting.join("Ewa", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, ewa));
    const lobby::Host& host = open_lobby(hosted);
    Player& jan = hosting.join("Jan", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, jan));
    CHECK(jan.client().own_row() == 2);

    ewa.leave();
    REQUIRE(hosting.run(hosted, [&] { return host.player_count() == 2; }));
    REQUIRE(hosting.run(hosted, [&] { return jan.client().player_count() == 2; }));

    Player& kasia = hosting.join("Kasia", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.settle(hosted, kasia));
    CHECK(kasia.client().step() == lobby::Step::LOBBY);
    CHECK(kasia.client().own_row() == 1);
    CHECK(host.player_count() == 3);
}

TEST_CASE("a player over the lobby's connections is let go", "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    for (std::size_t seat = 0; seat < lobby::HOST_SLOTS; ++seat) {
        Player& player =
            hosting.join(std::string(1, static_cast<char>('A' + seat)), wh::protocol::lan::GAME_ID, hosting.game_port);
        REQUIRE(hosting.settle(hosted, player));
        REQUIRE(player.client().step() == lobby::Step::LOBBY);
    }

    Player& over = hosting.join("Over", wh::protocol::lan::GAME_ID, hosting.game_port);
    REQUIRE(hosting.run(hosted, [&] { return over.gone(); }));
    CHECK(over.client().end() == lobby::End::CONNECTION_LOST);
    CHECK(open_lobby(hosted).player_count() == lobby::HOST_SLOTS + 1);
}

TEST_CASE("a map file goes to a joining player in pieces, and whole", "[wormnet]") {
    Hosting hosting;
    HostedLobbyOptions options = hosting.local_game();
    options.lobby.map.named.reset();
    // Three pieces and a bit.
    constexpr std::size_t PIECES = 3;
    std::vector<std::uint8_t> file(PIECES * lobby::MAP_PIECE_SIZE + 100);
    for (std::size_t at = 0; at < file.size(); ++at) {
        file[at] = static_cast<std::uint8_t>(at * 7U);
    }
    options.lobby.map.file = file;
    HostedLobby hosted(std::move(options), hosting.schemes, hosting.now);

    Player& player = hosting.join("Ewa", wh::protocol::lan::GAME_ID, hosting.game_port);
    // The system may hold the pieces and hand them to the player together,
    // so they are seen going on the host's side: one a pass, each once the
    // connection sent the one before.
    bool in_pieces = false;
    REQUIRE(hosting.run(hosted, [&] {
        const lobby::Host* const host = hosted.lobby();
        in_pieces = in_pieces || (host != nullptr && host->map_pending(0));
        return player.client().map().file == file;
    }));
    CHECK(in_pieces);
    CHECK(player.client().step() == lobby::Step::LOBBY);
    CHECK(player.client().map_ready());
    CHECK_FALSE(open_lobby(hosted).map_pending(0));
}

TEST_CASE("the host leaves: every player's connection ends with nothing said, and WormNET takes the game off",
          "[wormnet]") {
    Hosting hosting;
    HostedLobby hosted(hosting.wormnet_game(), hosting.schemes, hosting.now);
    REQUIRE(hosting.run(hosted, [&] { return hosted.lobby() != nullptr; }));
    Player& player = hosting.join("Ewa", GAME_ID, hosting.proxy.game_port());
    REQUIRE(hosting.settle(hosted, player));
    REQUIRE(player.client().step() == lobby::Step::LOBBY);

    hosted.close();
    CHECK(hosted.lobby() == nullptr);
    REQUIRE(hosting.run(hosted, [&] { return player.gone(); }));
    CHECK(player.client().end() == lobby::End::CONNECTION_LOST);
    REQUIRE(hosting.run(hosted, [&] { return !hosted.game().telling_wormnet(); }));
    CHECK(hosted.game().status() == HostedStatus::CLOSED);
    REQUIRE(hosting.wormnet.game_asked.size() == 2);
    CHECK(hosting.wormnet.game_asked.back().starts_with("Cmd=Close"));

    // Nobody is taken in any more.
    Player& late = hosting.join("Late", GAME_ID, hosting.proxy.game_port());
    hosting.run_on(hosted);
    CHECK(hosted.lobby() == nullptr);
    CHECK(late.client().step() != lobby::Step::LOBBY);
}

TEST_CASE("a game that does not open has no lobby", "[wormnet]") {
    Hosting hosting;
    // The game's port is taken.
    const auto taken = wh::network::TcpListener::open({.address = wh::network::LOOPBACK, .port = hosting.game_port});
    REQUIRE(taken.has_value());
    HostedLobby hosted(hosting.local_game(), hosting.schemes, hosting.now);
    hosting.run_on(hosted);
    CHECK(hosted.game().status() == HostedStatus::FAILED);
    CHECK(hosted.lobby() == nullptr);
}
