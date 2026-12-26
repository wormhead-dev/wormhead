// SPDX-License-Identifier: GPL-3.0-or-later
#include <lobby/lobby_view.hh>
#include <lobby/round_link.hh>

#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>
#include <wh/protocol/commands.hh>
#include <wh/protocol/framing.hh>
#include <wh/protocol/lan/discovery.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/version_info.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/session.hh>
#include <wh/protocol/session/stream_link.hh>
#include <wh/wormnet/lobby/hosted_lobby.hh>
#include <wh/wormnet/lobby/joined_lobby.hh>
#include <wh/wormnet/lobby/lobby_round.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <support/lobby.hh>
#include <support/loopback_ports.hh>
#include <support/quick_loopback.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using wh::network::TcpStream;
using wh::protocol::test::FakeSchemes;
using wh::protocol::test::framed;
using wh::protocol::test::map_name;
using wh::test::until;
using wh::wormnet::HostedLobby;
using wh::wormnet::HostedLobbyOptions;
using wh::wormnet::JoinedLobby;
using wh::wormnet::LobbyPlayer;
using wh::wormnet::LobbyRound;
using wh::wormnet::LobbyTeamRow;
using wh::wormnet::PlayedRounds;

namespace {

namespace commands = wh::protocol::commands;
namespace framing = wh::protocol::framing;
namespace lobby = wh::protocol::lobby;
namespace session = wh::protocol::session;

constexpr std::string_view THIS_MACHINE = "127.0.0.1";
// A frame of the test's clock.
constexpr std::int64_t FRAME = 10;
// How long after a round the host calls its players back.
constexpr std::int64_t CALL_BACK = 2000;
// The seed the host starts with, and the one its round leaves.
constexpr std::uint32_t SEED = 0x8000'0001;
constexpr std::uint32_t ROLLED_SEED = 77;
// WA.exe 3.8.1's logic version, which every machine here has.
constexpr std::int32_t VERSION = 500;

// A team of a player's store, by its name alone.
lobby::StoredTeam stored_team(std::string_view name) {
    lobby::StoredTeam team{};
    team[lobby::stored::IN_USE] = 1;
    std::ranges::transform(name, team.begin() + lobby::stored::NAME,
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
    return team;
}

// A game Ola hosts on the local network of this machine on `map`, which Ewa
// joins, and the clock they share.
struct Game {
    explicit Game(
        lobby::HostedMap map = {.named = map_name("Generated"), .file = {}, .oldest_version = -1, .fallback = {}},
        const std::vector<std::uint8_t>& rules = {})
        : hosted(local_game(std::move(map), rules), schemes, now) {}

    FakeSchemes schemes;
    std::uint16_t port = wh::test::free_port();
    std::int64_t now = 0;
    HostedLobby hosted;
    // None once the player's machine went.
    std::unique_ptr<JoinedLobby> player = std::make_unique<JoinedLobby>(
        wh::wormnet::JoinedLobbyOptions{
            .address = std::string(THIS_MACHINE),
            .port = port,
            .join = {.nick = "Ewa",
                     .game_id = std::string(wh::protocol::lan::GAME_ID),
                     .password = std::nullopt,
                     .flag = 1,
                     .version = {},
                     .seed = 1,
                     .plays_wormhead_rules = [](std::span<const std::uint8_t>) { return true; }}},
        schemes, now);
    JoinedLobby& joined = *player;

    [[nodiscard]] HostedLobbyOptions local_game(lobby::HostedMap&& map, const std::vector<std::uint8_t>& rules) const {
        HostedLobbyOptions options;
        options.game.name = "Garden";
        options.game.player = "Ola";
        options.game.game_at = {.address = wh::network::LOOPBACK, .port = port};
        options.lobby.scheme = {.builtin = 5, .modified = false, .body = {}};
        options.lobby.map = std::move(map);
        options.lobby.wormhead_rules = rules;
        return options;
    }

    // A frame of both machines at `at`, the clock then a frame on.
    void frame_at(std::int64_t at) {
        hosted.update(at);
        if (player) {
            player->update(at);
        }
        now = at + FRAME;
    }

    // Frames with the clock standing still, until `done`: the host's timers
    // wait while the bytes go on. Whether it came.
    [[nodiscard]] bool hold(const std::function<bool()>& done) {
        return until([&] {
            hosted.update(now);
            if (player) {
                player->update(now);
            }
            return done();
        });
    }

    // As many such frames as loopback bytes take to arrive, and more.
    void hold_a_while() {
        constexpr int HELD_FRAMES = 20;
        int held = 0;
        REQUIRE(hold([&] { return ++held == HELD_FRAMES; }));
    }

    [[nodiscard]] bool run(const std::function<bool()>& done) {
        return until([&] {
            hosted.update(now);
            if (player) {
                player->update(now);
            }
            now += FRAME;
            return done();
        });
    }

    // Each machine has its team in, everyone is ready, and the host starts.
    // Whether it did.
    [[nodiscard]] bool ready_and_start() {
        if (!run([&] { return joined.step() == lobby::Step::LOBBY; })) {
            return false;
        }

        // Each team brought clears every ready flag: the readies come last.
        lobby::Host* const host = hosted.lobby();
        return host != nullptr && host->bring_team(0, stored_team("Robaki")) &&
               joined.bring_team(0, stored_team("Dzdzownice")) &&
               run([&] { return joined.teams().size() == 2 && hosted.teams().size() == 2; }) && hosted.press_ready() &&
               run([&] { return joined.ready_takes(); }) && joined.press_ready() &&
               run([&] { return hosted.start_state().startable; }) && hosted.start(SEED);
    }

    // The same, until both have the round. Whether they do.
    [[nodiscard]] bool start() { return ready_and_start() && both_in_round(); }

    // The player's ready takes a start that waits for it, until both have
    // the round. Whether they did.
    [[nodiscard]] bool both_in_round() {
        return run([&] {
            if (joined.start_pending()) {
                joined.press_ready();
            }

            return hosted.round() != nullptr && joined.round() != nullptr;
        });
    }

    // The clock jumps to the host's call after a round, and then stands
    // still until everyone is back, so the wait takes few frames. Whether
    // they came.
    [[nodiscard]] bool called_back() {
        frame_at(now + CALL_BACK);
        return hold([&] { return hosted.everyone_back(); });
    }

    // The round is played on both machines, its sessions gone.
    void played(const lobby::RoundOver& over) {
        hosted.round_played(over, ROLLED_SEED, now);
        joined.round_played(over, now);
    }
};

// A frame of a round's session goes out now.
void send_frame(session::Session& online) {
    commands::Command frame;
    frame.id = commands::Id::FRAME_END;
    std::deque<commands::Command> queue{frame};
    REQUIRE(online.flush(queue));
    online.drain_now();
}

// The round's session on a machine, over the round's links.
std::unique_ptr<session::Session> session_of(const LobbyRound& round, std::size_t local) {
    auto setup = session::Setup::make({.peers = 2,
                                       .local = local,
                                       .logic_version = VERSION,
                                       .peer_versions = {VERSION, VERSION},
                                       .frame_capacity = session::FRAME_CAPACITY},
                                      round.links);
    REQUIRE(setup.has_value());
    return std::make_unique<session::Session>(std::move(setup).value());
}

}  // namespace

TEST_CASE("the host's round is handed over on its player's connection, from the lobby's tables", "[wormnet]") {
    Game game;
    REQUIRE(game.start());
    const LobbyRound& hosted = *game.hosted.round();
    const LobbyRound& joined = *game.joined.round();

    CHECK(hosted.choices.local_slot == 0);
    CHECK(hosted.choices.local_name == "Ola");
    CHECK(hosted.choices.seed == SEED);
    CHECK(hosted.choices.logic_version == VERSION);
    CHECK_FALSE(hosted.choices.from_wormnet);
    CHECK(hosted.choices.map_name == "Generated");
    CHECK(joined.choices.map_name == "Generated");
    CHECK(hosted.choices.map_flag);
    CHECK(joined.choices.map_flag);
    CHECK(hosted.choices.builtin_scheme == 5);
    CHECK_FALSE(hosted.next_round);
    // The host's and the player's tables are the same.
    CHECK(hosted.choices.players == joined.choices.players);
    CHECK(hosted.choices.teams == joined.choices.teams);
    CHECK(joined.choices.seed == SEED);
    CHECK(joined.choices.local_slot == 1);
    REQUIRE(hosted.links.size() == 1);

    // A frame the host's session sends reaches the player's.
    const std::unique_ptr<session::Session> host_session = session_of(hosted, 0);
    const std::unique_ptr<session::Session> player_session = session_of(joined, 1);
    commands::Command frame;
    frame.id = commands::Id::FRAME_END;
    std::deque<commands::Command> queue{frame};
    REQUIRE(host_session->flush(queue));
    host_session->drain_now();
    REQUIRE(game.run([&] {
        host_session->service();
        player_session->service();
        return !player_session->inbound(0).empty();
    }));
}

TEST_CASE("what the player's round sends before the host's is handed over, and during it, reaches the host's",
          "[wormnet]") {
    Game game;
    REQUIRE(game.ready_and_start());
    // The player has its round as the start comes; the host's waits for
    // timer 3's first look, and the clock stands still.
    REQUIRE(game.hold([&] { return game.joined.round() != nullptr; }));
    const std::unique_ptr<session::Session> player_session = session_of(*game.joined.round(), 1);
    send_frame(*player_session);
    game.hold_a_while();
    CHECK(game.hosted.round() == nullptr);

    REQUIRE(game.run([&] { return game.hosted.round() != nullptr; }));
    const std::unique_ptr<session::Session> host_session = session_of(*game.hosted.round(), 0);
    const auto heard = [&] {
        return game.run([&] {
            host_session->service();
            player_session->service();
            return !host_session->inbound(1).empty();
        });
    };
    REQUIRE(heard());
    host_session->pop_inbound(1);
    send_frame(*player_session);
    REQUIRE(heard());
}

TEST_CASE("the host's round is handed over at timer 3's first look, 100 ms after the start", "[wormnet]") {
    constexpr std::int64_t FIRST_LOOK = 100;

    Game game;
    REQUIRE(game.ready_and_start());
    const std::int64_t started = game.now;
    for (std::int64_t at = started; at < started + FIRST_LOOK; at += FRAME) {
        game.frame_at(at);
        CHECK(game.hosted.round() == nullptr);
    }

    game.frame_at(started + FIRST_LOOK);
    CHECK(game.hosted.round() != nullptr);
}

TEST_CASE("a player whose connection went before the round is handed over plays on a link already lost", "[wormnet]") {
    Game game;
    REQUIRE(game.ready_and_start());
    REQUIRE(game.hold([&] { return game.joined.round() != nullptr; }));
    // The player's machine goes while timer 3 looks.
    game.player.reset();
    game.hold_a_while();

    REQUIRE(game.run([&] { return game.hosted.round() != nullptr; }));
    REQUIRE(game.hosted.round()->links.size() == 1);
    CHECK_FALSE(game.hosted.round()->links.front()->connected());
}

TEST_CASE("a hosted game on a map file plays its round on the file on every machine", "[wormnet]") {
    const std::vector<std::uint8_t> file{1, 0, 0, 0, 2, 3, 4};
    Game game({.named = std::nullopt, .file = file, .oldest_version = -1, .fallback = {}});
    REQUIRE(game.start());
    const LobbyRound* const hosted = game.hosted.round();
    const LobbyRound* const joined = game.joined.round();
    REQUIRE(hosted != nullptr);
    REQUIRE(joined != nullptr);
    CHECK(hosted->choices.map_thm == file);
    CHECK(hosted->choices.map_name.empty());
    CHECK(joined->choices.map_thm == file);
}

TEST_CASE("a round carries the game's WORMHEAD rules block to both machines", "[wormnet]") {
    const std::vector<std::uint8_t> rules{1, 2, 3};
    Game game({.named = map_name("Generated"), .file = {}, .oldest_version = -1, .fallback = {}}, rules);
    REQUIRE(game.start());
    const LobbyRound* const hosted = game.hosted.round();
    const LobbyRound* const joined = game.joined.round();
    REQUIRE(hosted != nullptr);
    REQUIRE(joined != nullptr);
    CHECK(hosted->choices.wormhead_rules == rules);
    CHECK(joined->choices.wormhead_rules == rules);
}

TEST_CASE("the host who leaves during a round has no round left", "[wormnet]") {
    Game game;
    REQUIRE(game.start());
    game.hosted.close();
    CHECK(game.hosted.round() == nullptr);
}

TEST_CASE("what the host's round sent last reaches its player before the lobby takes the connection back",
          "[wormnet]") {
    Game game;
    REQUIRE(game.start());
    const std::unique_ptr<session::Session> player_session = session_of(*game.joined.round(), 1);
    {
        const std::unique_ptr<session::Session> host_session = session_of(*game.hosted.round(), 0);
        commands::Command frame;
        frame.id = commands::Id::FRAME_END;
        std::deque<commands::Command> queue{frame};
        REQUIRE(host_session->flush(queue));
        host_session->drain_now();
    }

    game.hosted.round_played({.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true}, ROLLED_SEED,
                             game.now);
    REQUIRE(game.run([&] {
        player_session->service();
        return !player_session->inbound(0).empty();
    }));
}

TEST_CASE("after a round the players are called back, and the next starts with the seed it left", "[wormnet]") {
    constexpr lobby::RoundOver RED_WON{.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true};

    Game game;
    REQUIRE(game.start());
    CHECK(game.hosted.played_rounds() == PlayedRounds{});
    CHECK(game.joined.played_rounds() == PlayedRounds{});
    // The match's first round has none before it.
    CHECK(game.hosted.round()->rounds_before == 0);
    CHECK(game.joined.round()->rounds_before == 0);
    game.played(RED_WON);
    CHECK(game.hosted.round() == nullptr);
    CHECK(game.hosted.stage() == lobby::HostStage::END_SCREEN);
    CHECK_FALSE(game.hosted.everyone_back());
    CHECK_FALSE(game.hosted.start_next_round());
    CHECK(game.hosted.played_rounds() == PlayedRounds{.count = 1, .last = RED_WON});
    CHECK(game.joined.played_rounds() == PlayedRounds{.count = 1, .last = RED_WON});
    // The host is back, its player not yet.
    const std::vector<LobbyPlayer> coming = game.hosted.players();
    REQUIRE(coming.size() == 2);
    CHECK(coming[0].back);
    CHECK_FALSE(coming[1].back);

    // Once the player is back, both machines show it so. Each side's team
    // is in, so the start and the host's ready show.
    REQUIRE(game.called_back());
    CHECK(game.hosted.players()[1].back);
    CHECK(game.hosted.next_round_shows());
    REQUIRE(game.run([&] {
        const std::vector<LobbyPlayer> players = game.joined.players();
        return std::ranges::all_of(players, [](const LobbyPlayer& player) { return player.back; });
    }));
    // The host's team, red, won the round, and the player's didn't.
    for (const std::vector<LobbyTeamRow>& teams : {game.hosted.teams(), game.joined.teams()}) {
        REQUIRE(teams.size() == 2);
        CHECK(teams[0].wins == 1);
        CHECK(teams[1].wins == 0);
    }

    // Every ready flag went with the round, but the player's own still
    // stands from the lobby: its first press takes it back, and the second
    // sets it again.
    CHECK_FALSE(game.hosted.start_next_round());
    REQUIRE(game.hosted.press_ready());
    REQUIRE(game.run([&] { return game.joined.ready_takes(); }));
    REQUIRE(game.joined.press_ready());
    REQUIRE(game.run([&] { return game.joined.ready_takes(); }));
    CHECK_FALSE(game.hosted.can_start_next_round());
    REQUIRE(game.joined.press_ready());
    REQUIRE(game.run([&] { return game.hosted.can_start_next_round(); }));
    REQUIRE(game.hosted.start_next_round());
    REQUIRE(game.both_in_round());
    CHECK(game.hosted.round()->next_round);
    CHECK(game.joined.round()->next_round);
    CHECK(game.hosted.round()->choices.seed == ROLLED_SEED);
    CHECK(game.joined.round()->choices.seed == ROLLED_SEED);
    // It comes after the round played, as its recording counts.
    CHECK(game.hosted.round()->rounds_before == 1);
    CHECK(game.joined.round()->rounds_before == 1);

    // A draw: the count goes on, and how it ended is the last round's.
    constexpr lobby::RoundOver DRAW{.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false};
    game.played(DRAW);
    CHECK(game.hosted.played_rounds() == PlayedRounds{.count = 2, .last = DRAW});
    CHECK(game.joined.played_rounds() == PlayedRounds{.count = 2, .last = DRAW});

    // After a later round the player's own flag goes too: one press each,
    // and the player is never left behind by the start.
    CHECK_FALSE(game.hosted.ready_takes());
    REQUIRE(game.called_back());
    CHECK_FALSE(game.hosted.can_start_next_round());
    CHECK_FALSE(game.hosted.start_next_round());
    CHECK(game.hosted.ready_takes());
    REQUIRE(game.hosted.press_ready());
    REQUIRE(game.run([&] { return game.joined.ready_takes(); }));
    REQUIRE(game.joined.press_ready());
    REQUIRE(game.run([&] { return game.hosted.can_start_next_round(); }));
    REQUIRE(game.hosted.start_next_round());
    REQUIRE(game.run([&] { return game.hosted.round() != nullptr && game.joined.round() != nullptr; }));
    CHECK(game.joined.round()->next_round);
    CHECK(game.hosted.round()->rounds_before == 2);
    CHECK(game.joined.round()->rounds_before == 2);

    // The game closed has played none, and shows no start.
    game.hosted.close();
    CHECK(game.hosted.played_rounds() == PlayedRounds{});
    CHECK_FALSE(game.hosted.next_round_shows());
}

TEST_CASE("between rounds the host calls its players back every 2 s", "[wormnet]") {
    constexpr std::int64_t CALLED_FOR = 5000;
    constexpr std::int64_t STEP = 100;
    constexpr std::size_t LARGEST_MESSAGE = 0x10000;

    Game game;
    REQUIRE(game.start());
    // The player's round goes on: what the host sends stays in its link's
    // stream.
    const LobbyRound* const joined = game.joined.round();
    REQUIRE(joined != nullptr);
    REQUIRE_FALSE(joined->links.empty());
    auto* const link = dynamic_cast<session::StreamLink*>(joined->links.front());
    REQUIRE(link != nullptr);
    const std::int64_t played = game.now;
    game.hosted.round_played({.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true}, ROLLED_SEED,
                             played);
    for (std::int64_t at = played; at <= played + CALLED_FOR; at += STEP) {
        game.frame_at(at);
    }

    game.hold_a_while();
    framing::Receiver stream = link->take_receiver();
    std::size_t calls = 0;
    for (auto body = stream.receive(LARGEST_MESSAGE); body.has_value(); body = stream.receive(LARGEST_MESSAGE)) {
        if (lobby::opcode_of(*body) == lobby::Opcode::RETURN_CALL) {
            ++calls;
        }
    }

    CHECK(calls == 2);
}

TEST_CASE("what a player sends the host's lobby while the host's round plays reaches the lobby after it", "[wormnet]") {
    // WA.exe's players chat on the end screen, which a player's round may
    // reach first: a connection the test plays joins, and says its line
    // while the host's round still plays.
    Game game;
    game.player.reset();
    REQUIRE(game.run([&] { return game.hosted.lobby() != nullptr; }));
    REQUIRE(game.hosted.lobby()->bring_team(0, stored_team("Robaki")));

    TcpStream ewa(std::string(THIS_MACHINE), game.port);
    lobby::RandGenerator random(1);
    ewa.send(framed(lobby::join_request("Ewa", wh::protocol::lan::GAME_ID, lobby::join_block(random))));
    ewa.send(framed(lobby::player_info(
        {.nick = "Ewa", .blob = lobby::encode_version_info({}), .flag = 1, .league = "", .league_byte = 0})));
    const auto run = [&](const std::function<bool()>& done) {
        return game.run([&] {
            ewa.update();
            std::ignore = ewa.take_received();
            return done();
        });
    };
    REQUIRE(run([&] { return game.hosted.players().size() == 2; }));
    REQUIRE(game.hosted.press_ready());
    ewa.send(framed(lobby::ready_flag({.ready = 1, .row = 1})));
    REQUIRE(run([&] { return game.hosted.start_state().startable; }));
    REQUIRE(game.hosted.start(SEED));
    REQUIRE(run([&] { return game.hosted.round() != nullptr; }));

    // Ewa's round is over, and the host's plays on.
    ewa.send(framed(lobby::chat("GLB:Ewa:ALL:Good game")));
    REQUIRE(run([&] { return ewa.unsent() == 0; }));
    game.hold_a_while();
    game.hosted.round_played({.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true}, ROLLED_SEED,
                             game.now);
    REQUIRE(run([&] {
        return std::ranges::any_of(game.hosted.chat(), [](const wh::wormnet::LobbyChatLine& line) {
            return line.from == "Ewa" && line.text == "Good game";
        });
    }));
}

TEST_CASE(
    "between rounds the host sees a lost connection and a player who left until everyone else is back, and whose "
    "game is too old to go back",
    "[wormnet]") {
    // A build of logic version 66, the last whose end screen can't go back
    // to the lobby: its join's version words, and no game named.
    constexpr std::uint32_t OLD_VERSION = 66;
    constexpr std::uint32_t FIRST_VERSION_BASE = 16'000'000;
    constexpr std::uint32_t THIRD_VERSION_BASE = 17'000'000;
    lobby::JoinBlock old_block{};
    old_block[0] = FIRST_VERSION_BASE + OLD_VERSION;
    old_block[1] = old_block[0];
    old_block[2] = THIRD_VERSION_BASE + OLD_VERSION;
    lobby::RandGenerator random(1);

    Game game;
    game.player.reset();
    REQUIRE(game.run([&] { return game.hosted.lobby() != nullptr; }));
    REQUIRE(game.hosted.lobby()->bring_team(0, stored_team("Robaki")));
    TcpStream ewa(std::string(THIS_MACHINE), game.port);
    ewa.send(framed(lobby::join_request("Ewa", "", old_block)));
    ewa.send(framed(lobby::player_info(
        {.nick = "Ewa", .blob = lobby::encode_version_info({}), .flag = 1, .league = "", .league_byte = 0})));
    auto zoe = std::make_unique<TcpStream>(std::string(THIS_MACHINE), game.port);
    zoe->send(framed(lobby::join_request("Zoe", wh::protocol::lan::GAME_ID, lobby::join_block(random))));
    zoe->send(framed(lobby::player_info(
        {.nick = "Zoe", .blob = lobby::encode_version_info({}), .flag = 1, .league = "", .league_byte = 0})));
    TcpStream iga(std::string(THIS_MACHINE), game.port);
    iga.send(framed(lobby::join_request("Iga", wh::protocol::lan::GAME_ID, lobby::join_block(random))));
    iga.send(framed(lobby::player_info(
        {.nick = "Iga", .blob = lobby::encode_version_info({}), .flag = 1, .league = "", .league_byte = 0})));
    const auto run = [&](const std::function<bool()>& done) {
        return game.run([&] {
            ewa.update();
            std::ignore = ewa.take_received();
            if (zoe) {
                zoe->update();
                std::ignore = zoe->take_received();
            }

            iga.update();
            std::ignore = iga.take_received();
            return done();
        });
    };
    REQUIRE(run([&] { return game.hosted.players().size() == 4; }));
    REQUIRE(game.hosted.players()[1].nick == "Ewa");
    REQUIRE(game.hosted.players()[3].nick == "Iga");
    // Only the end screen asks.
    CHECK(game.hosted.too_old_to_go_back().empty());
    REQUIRE(game.hosted.press_ready());
    ewa.send(framed(lobby::ready_flag({.ready = 1, .row = 1})));
    zoe->send(framed(lobby::ready_flag({.ready = 1, .row = 2})));
    iga.send(framed(lobby::ready_flag({.ready = 1, .row = 3})));
    REQUIRE(run([&] { return game.hosted.start_state().startable; }));
    REQUIRE(game.hosted.start(SEED));
    REQUIRE(run([&] { return game.hosted.round() != nullptr; }));
    game.hosted.round_played({.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true}, ROLLED_SEED,
                             game.now);
    CHECK(game.hosted.too_old_to_go_back() == std::vector<std::string>{"Ewa"});
    CHECK_FALSE(game.hosted.players()[2].lost);

    // Zoe's machine goes while Ewa isn't back: Zoe is lost, and counts as
    // back.
    zoe.reset();
    REQUIRE(run([&] { return game.hosted.players()[2].lost; }));
    CHECK(game.hosted.players()[2].back);
    CHECK_FALSE(game.hosted.players()[1].lost);
    CHECK_FALSE(game.hosted.players()[1].back);
    CHECK_FALSE(game.hosted.players()[2].left);

    // Iga leaves the game, and says so: she left, and counts as back.
    iga.send(framed(lobby::word_message(lobby::Opcode::QUITTING, 3)));
    iga.close();
    REQUIRE(run([&] { return game.hosted.players()[3].back; }));
    CHECK(game.hosted.players()[3].left);
    CHECK_FALSE(game.hosted.players()[3].lost);

    // Ewa back, Zoe's and Iga's rows go, and Ewa's game still can't go back.
    ewa.send(framed(lobby::word_message(lobby::Opcode::RETURNED, 1)));
    REQUIRE(run([&] { return game.hosted.players().size() == 2; }));
    CHECK(game.hosted.players()[1].nick == "Ewa");
    CHECK(std::ranges::none_of(game.hosted.players(),
                               [](const LobbyPlayer& player) { return player.lost || player.left; }));
    CHECK(game.hosted.everyone_back());
    CHECK_FALSE(game.hosted.can_go_back_to_lobby());
    CHECK(game.hosted.too_old_to_go_back() == std::vector<std::string>{"Ewa"});
}

TEST_CASE("after the match's last round the host goes back to the lobby, and the player with it", "[wormnet]") {
    Game game;
    REQUIRE(game.start());
    game.played({.end = lobby::RoundEnd::MATCH_OVER, .winner_alliance = 0, .counted = true});
    CHECK(game.hosted.stage() == lobby::HostStage::MATCH_OVER);
    CHECK_FALSE(game.hosted.start_next_round());

    REQUIRE(game.run([&] { return game.hosted.can_go_back_to_lobby(); }));
    CHECK(game.joined.played_rounds().count == 1);
    // Everyone is back on the match-over screen too.
    CHECK(game.hosted.players()[1].back);
    REQUIRE(game.run([&] { return game.joined.players()[1].back; }));
    CHECK(game.joined.step() == lobby::Step::MATCH_OVER);
    REQUIRE(game.hosted.back_to_lobby());
    CHECK(game.hosted.stage() == lobby::HostStage::LOBBY);
    CHECK(game.hosted.played_rounds() == PlayedRounds{});
    REQUIRE(game.run([&] { return game.joined.step() == lobby::Step::LOBBY; }));
    CHECK(game.joined.played_rounds() == PlayedRounds{});
    // In the lobby nobody is back from a round.
    const std::vector<LobbyPlayer> players = game.hosted.players();
    REQUIRE(players.size() == 2);
    CHECK_FALSE(players[0].back);
    CHECK_FALSE(players[1].back);
    CHECK_FALSE(game.joined.players().front().back);
    // The wins are cleared on both machines.
    REQUIRE(game.run([&] { return game.joined.teams().front().wins == 0; }));
    CHECK(game.hosted.teams().front().wins == 0);
    // A second time, nothing.
    CHECK_FALSE(game.hosted.back_to_lobby());
}

TEST_CASE("a match started again from the lobby starts from its first round, whatever the last one played",
          "[wormnet]") {
    constexpr lobby::RoundOver RED_WON{.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true};

    // Two rounds, the second the last.
    Game game;
    REQUIRE(game.start());
    game.played(RED_WON);
    REQUIRE(game.called_back());
    REQUIRE(game.hosted.press_ready());
    REQUIRE(game.run([&] { return game.joined.ready_takes(); }));
    REQUIRE(game.joined.press_ready());
    REQUIRE(game.run([&] { return game.joined.ready_takes(); }));
    REQUIRE(game.joined.press_ready());
    REQUIRE(game.run([&] { return game.hosted.can_start_next_round(); }));
    REQUIRE(game.hosted.start_next_round());
    REQUIRE(game.both_in_round());
    REQUIRE(game.hosted.round()->rounds_before == 1);
    game.played({.end = lobby::RoundEnd::MATCH_OVER, .winner_alliance = 0, .counted = true});

    // Back to the lobby, and the match started again.
    REQUIRE(game.run([&] { return game.hosted.can_go_back_to_lobby(); }));
    REQUIRE(game.hosted.back_to_lobby());
    REQUIRE(game.run([&] { return game.joined.step() == lobby::Step::LOBBY; }));
    // The teams stay; both ready again, and the host starts.
    REQUIRE(game.hosted.press_ready());
    REQUIRE(game.run([&] { return game.joined.ready_takes(); }));
    REQUIRE(game.joined.press_ready());
    REQUIRE(game.run([&] { return game.hosted.start_state().startable; }));

    REQUIRE(game.hosted.start(SEED));
    REQUIRE(game.both_in_round());
    CHECK_FALSE(game.hosted.round()->next_round);
    CHECK(game.hosted.round()->rounds_before == 0);
    CHECK(game.joined.round()->rounds_before == 0);
}

TEST_CASE("a round that didn't end closes every player's connection", "[wormnet]") {
    Game game;
    REQUIRE(game.start());
    game.hosted.round_played({}, ROLLED_SEED, game.now);
    CHECK(game.hosted.stage() == lobby::HostStage::ENDED);
    CHECK(game.hosted.played_rounds() == PlayedRounds{});
    // The player's round sees the host go.
    session::Link& link = *game.joined.round()->links.front();
    REQUIRE(game.run([&] { return !link.connected(); }));
    game.joined.round_played({}, game.now);
    CHECK(game.joined.gone());
    CHECK(game.joined.played_rounds() == PlayedRounds{});
}

TEST_CASE("a player whose connection broke during the round is back at once, and then leaves", "[wormnet]") {
    Game game;
    REQUIRE(game.start());
    session::Link& link = *game.hosted.round()->links.front();
    // The player's machine goes, and its connection with it.
    game.player.reset();
    REQUIRE(game.run([&] { return !link.connected(); }));

    game.hosted.round_played({.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true}, ROLLED_SEED,
                             game.now);
    REQUIRE(game.run([&] { return game.hosted.players().size() == 1; }));
    CHECK(game.hosted.everyone_back());
}

TEST_CASE("a player's row shows its lost connection, that it left, and whether it is back, only between rounds",
          "[wormnet]") {
    namespace lobby = wh::protocol::lobby;
    std::array<lobby::PlayerRow, lobby::PLAYER_ROWS> rows{};
    rows[0][lobby::row::PRESENT] = 1;
    rows[1][lobby::row::PRESENT] = 1;
    rows[1][lobby::row::LOADED] = 1;
    rows[2][lobby::row::PRESENT] = 1;
    rows[2][lobby::row::LOADED] = 1;
    const std::vector<std::size_t> lost{1};
    const std::vector<std::size_t> left{2};
    const std::vector<LobbyPlayer> between = wh::wormnet::lobby_players(rows, true, {.lost = lost, .left = left});
    REQUIRE(between.size() == 3);
    CHECK_FALSE(between[0].lost);
    CHECK_FALSE(between[0].left);
    CHECK(between[1].lost);
    CHECK_FALSE(between[1].left);
    CHECK(between[1].back);
    CHECK(between[2].left);
    CHECK_FALSE(between[2].lost);
    const std::vector<LobbyPlayer> in_lobby = wh::wormnet::lobby_players(rows, false, {.lost = lost, .left = left});
    REQUIRE(in_lobby.size() == 3);
    CHECK_FALSE(in_lobby[1].lost);
    CHECK_FALSE(in_lobby[1].back);
    CHECK_FALSE(in_lobby[2].left);
}

TEST_CASE("a timed-out peer is disconnected through RoundLink so the client enters HOST_LOST", "[wormnet]") {
    Game game;
    REQUIRE(game.start());
    const LobbyRound* const hosted_round = game.hosted.round();
    const LobbyRound* const joined_round = game.joined.round();
    REQUIRE(hosted_round != nullptr);
    REQUIRE(joined_round != nullptr);
    if (hosted_round == nullptr || joined_round == nullptr) {
        return;
    }

    const std::unique_ptr<session::Session> host = session_of(*hosted_round, 0);
    const std::unique_ptr<session::Session> client = session_of(*joined_round, 1);

    session::RoundExchangeOptions options;
    options.reveal_timeout_ticks = 3;
    session::RoundExchange host_ex(*host, options);
    session::RoundExchange client_ex(*client, options);
    host_ex.start_round(0);
    client_ex.start_round(0);
    REQUIRE(host_ex.submit_local({}, {.round = 0, .teams = {}}).has_value());
    REQUIRE(client_ex.submit_local({}, {.round = 0, .teams = {}}).has_value());

    // Send the client's commit so the host lists peer 1 in CLOSE_LIST and
    // enters REVEALING.
    client_ex.tick();
    REQUIRE(game.run([&] {
        host->service();
        client->service();
        host_ex.tick();
        return host_ex.phase() == session::RoundPhase::REVEALING;
    }));
    // Withhold the client's reveal (do not tick client_ex) until timeout closes
    // the host link and TCP close reaches the client via RoundLink::carry().
    REQUIRE(game.run([&] {
        host->service();
        client->service();
        host_ex.tick();
        return !client->playing(0);
    }));
    client_ex.tick();
    CHECK(client_ex.phase() == session::RoundPhase::HOST_LOST);
    CHECK(host_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(host_ex.result().left_peers ==
          std::vector<session::RoundFault>{{.peer = 1, .fault = session::RoundPeerFault::REVEAL_TIMEOUT}});
    CHECK_FALSE(hosted_round->links.front()->connected());
    CHECK_FALSE(joined_round->links.front()->connected());
}

TEST_CASE("a standard WA session closing a RoundLink leaves the TCP transport open", "[wormnet]") {
    Game game;
    REQUIRE(game.start());
    const LobbyRound* const hosted_round = game.hosted.round();
    const LobbyRound* const joined_round = game.joined.round();
    REQUIRE(hosted_round != nullptr);
    REQUIRE(joined_round != nullptr);
    if (hosted_round == nullptr || joined_round == nullptr) {
        return;
    }

    const std::unique_ptr<session::Session> host = session_of(*hosted_round, 0);
    REQUIRE_FALSE(host->round_channel());
    REQUIRE(host->set_peer_state(1, session::LeaveReason::LEFT));
    CHECK_FALSE(hosted_round->links.front()->connected());
    // Pump several frames; the client's transport stays open without round-channel opt-in.
    for (int frame = 0; frame < 10; ++frame) {
        game.frame_at(game.now);
    }
    CHECK(joined_round->links.front()->connected());
}

TEST_CASE("closing a round link during lobby handoff disconnects the TCP client without an extra carry", "[wormnet]") {
    Game game;
    REQUIRE(game.start());
    const LobbyRound* const hosted_round = game.hosted.round();
    const LobbyRound* const joined_round = game.joined.round();
    REQUIRE(hosted_round != nullptr);
    REQUIRE(joined_round != nullptr);
    if (hosted_round == nullptr || joined_round == nullptr) {
        return;
    }

    const std::unique_ptr<session::Session> client = session_of(*joined_round, 1);
    session::RoundExchange client_ex(*client);
    client_ex.start_round(0);
    REQUIRE(client_ex.submit_local({}, {.round = 0, .teams = {}}).has_value());
    {
        const std::unique_ptr<session::Session> host = session_of(*hosted_round, 0);
        session::RoundExchange host_ex(*host);
        host_ex.start_round(0);
        REQUIRE(host_ex.submit_local({}, {.round = 0, .teams = {}}).has_value());

        // Drop peer 1 on the host (as final-drain timeout does) and hand the
        // connection back to the lobby immediately without another carry() call.
        REQUIRE(host->set_peer_state(1, session::LeaveReason::BACKLOG_RAN_OUT));
    }

    game.hosted.round_played({.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true}, ROLLED_SEED,
                             game.now);

    REQUIRE(game.run([&] {
        client->service();
        client_ex.tick();
        return client_ex.phase() == session::RoundPhase::HOST_LOST;
    }));
    CHECK_FALSE(joined_round->links.front()->connected());
}

TEST_CASE("aborting a backpressured round link during lobby handoff disconnects the client immediately", "[wormnet]") {
    Game game;
    REQUIRE(game.start());
    const LobbyRound* const hosted_round = game.hosted.round();
    const LobbyRound* const joined_round = game.joined.round();
    REQUIRE(hosted_round != nullptr);
    REQUIRE(joined_round != nullptr);
    if (hosted_round == nullptr || joined_round == nullptr) {
        return;
    }

    const std::unique_ptr<session::Session> client = session_of(*joined_round, 1);
    session::RoundExchange client_ex(*client);
    client_ex.start_round(0);
    REQUIRE(client_ex.submit_local({}, {.round = 0, .teams = {}}).has_value());
    {
        const std::unique_ptr<session::Session> host = session_of(*hosted_round, 0);
        session::RoundExchange host_ex(*host);
        host_ex.start_round(0);
        REQUIRE(host_ex.submit_local({}, {.round = 0, .teams = {}}).has_value());

        // Queue more bytes than the loopback socket buffers hold without
        // pumping the client so the host TCP stream stays backpressured.
        const std::vector<std::uint8_t> filler(std::size_t{64} * 1024, 0xA5);
        for (int batch = 0; batch < 128 && hosted_round->links.front()->send_backlog() == 0; ++batch) {
            REQUIRE(hosted_round->links.front()->send(filler).has_value());
            game.hosted.update(game.now);
        }
        REQUIRE(hosted_round->links.front()->send_backlog() > 0);
        REQUIRE(host->set_peer_state(1, session::LeaveReason::BACKLOG_RAN_OUT));
        CHECK_FALSE(hosted_round->links.front()->connected());
    }

    game.hosted.round_played({.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true}, ROLLED_SEED,
                             game.now);

    REQUIRE(game.run([&] {
        client->service();
        client_ex.tick();
        return client_ex.phase() == session::RoundPhase::HOST_LOST;
    }));
    CHECK_FALSE(joined_round->links.front()->connected());
}

TEST_CASE("HostedRound::carry aborts a dropped backpressured link before flushing", "[wormnet]") {
    Game game;
    REQUIRE(game.start());
    const LobbyRound* const hosted_round = game.hosted.round();
    const LobbyRound* const joined_round = game.joined.round();
    REQUIRE(hosted_round != nullptr);
    REQUIRE(joined_round != nullptr);
    if (hosted_round == nullptr || joined_round == nullptr) {
        return;
    }

    const std::unique_ptr<session::Session> host = session_of(*hosted_round, 0);
    const std::unique_ptr<session::Session> client = session_of(*joined_round, 1);
    session::RoundExchange host_ex(*host);
    session::RoundExchange client_ex(*client);
    host_ex.start_round(0);
    client_ex.start_round(0);

    const std::vector<std::uint8_t> filler(std::size_t{64} * 1024, 0xA5);
    for (int batch = 0; batch < 128 && hosted_round->links.front()->send_backlog() == 0; ++batch) {
        REQUIRE(hosted_round->links.front()->send(filler).has_value());
        game.hosted.update(game.now);
    }
    REQUIRE(hosted_round->links.front()->send_backlog() > 0);
    REQUIRE(host->set_peer_state(1, session::LeaveReason::BACKLOG_RAN_OUT));
    CHECK_FALSE(hosted_round->links.front()->connected());
    // Active carry aborts the socket before round_played() is called.
    game.hosted.update(game.now);
    REQUIRE(game.run([&] {
        client->service();
        client_ex.tick();
        return client_ex.phase() == session::RoundPhase::HOST_LOST;
    }));
    CHECK_FALSE(joined_round->links.front()->connected());
}

TEST_CASE("dropping a writable round link discards queued bytes on both host and client", "[wormnet]") {
    constexpr std::array<std::uint8_t, 16> MARKER = {0x5A, 0xA5, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66,
                                                     0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
    const auto saw_marker = [&](const std::vector<std::uint8_t>& bytes) {
        return !std::ranges::search(bytes, MARKER).empty();
    };

    SECTION("host drops link via HostedRound::carry") {
        Game game;
        REQUIRE(game.start());
        const LobbyRound* const hosted_round = game.hosted.round();
        const LobbyRound* const joined_round = game.joined.round();
        REQUIRE(hosted_round != nullptr);
        REQUIRE(joined_round != nullptr);
        if (hosted_round == nullptr || joined_round == nullptr) {
            return;
        }

        const std::unique_ptr<session::Session> host = session_of(*hosted_round, 0);
        const std::unique_ptr<session::Session> client = session_of(*joined_round, 1);
        session::RoundExchange host_ex(*host);
        session::RoundExchange client_ex(*client);
        host_ex.start_round(0);
        client_ex.start_round(0);
        REQUIRE(hosted_round->links.front()->send_backlog() == 0);
        REQUIRE(hosted_round->links.front()->send(MARKER).has_value());
        REQUIRE(host->set_peer_state(1, session::LeaveReason::LEFT));
        game.hosted.update(game.now);

        std::vector<std::uint8_t> received;
        bool lost = false;
        REQUIRE(game.run([&] {
            while (const auto packet = joined_round->links.front()->receive(session::FRAME_CAPACITY)) {
                received.insert(received.end(), packet->begin(), packet->end());
            }
            if (!joined_round->links.front()->connected()) {
                lost = true;
            }
            return lost;
        }));
        CHECK_FALSE(saw_marker(received));
    }

    SECTION("client drops link via JoinedLobby::update") {
        Game game;
        REQUIRE(game.start());
        const LobbyRound* const hosted_round = game.hosted.round();
        const LobbyRound* const joined_round = game.joined.round();
        REQUIRE(hosted_round != nullptr);
        REQUIRE(joined_round != nullptr);
        if (hosted_round == nullptr || joined_round == nullptr) {
            return;
        }

        const std::unique_ptr<session::Session> host = session_of(*hosted_round, 0);
        const std::unique_ptr<session::Session> client = session_of(*joined_round, 1);
        session::RoundExchange host_ex(*host);
        session::RoundExchange client_ex(*client);
        host_ex.start_round(0);
        client_ex.start_round(0);
        REQUIRE(joined_round->links.front()->send_backlog() == 0);
        REQUIRE(joined_round->links.front()->send(MARKER).has_value());
        REQUIRE(client->set_peer_state(0, session::LeaveReason::LEFT));
        game.joined.update(game.now);

        std::vector<std::uint8_t> received;
        bool lost = false;
        REQUIRE(game.run([&] {
            while (const auto packet = hosted_round->links.front()->receive(session::FRAME_CAPACITY)) {
                received.insert(received.end(), packet->begin(), packet->end());
            }
            if (!hosted_round->links.front()->connected()) {
                lost = true;
            }
            return lost;
        }));
        CHECK_FALSE(saw_marker(received));
    }

    SECTION("RoundLink::carry aborts before flushing bytes staged directly in TcpStream") {
        auto listener = wh::network::TcpListener::open({.address = wh::network::LOOPBACK});
        REQUIRE(listener.has_value());
        const auto endpoint = listener->local_endpoint();
        REQUIRE(endpoint.has_value());
        if (!endpoint.has_value()) {
            return;
        }
        TcpStream client(std::string(THIS_MACHINE), endpoint->port);
        std::optional<TcpStream> server;
        REQUIRE(until([&] {
            client.update();
            if (!server) {
                server = listener->accept();
            }
            if (server) {
                server->update();
            }
            return client.state() == wh::network::StreamState::OPEN && server &&
                   server->state() == wh::network::StreamState::OPEN;
        }));
        if (!server.has_value()) {
            return;
        }
        wh::test::answer_at_once(client);
        wh::test::answer_at_once(*server);

        wh::wormnet::RoundLink round_link(framing::Receiver{framing::Channel::GAME});
        round_link.link().set_round_transport(true);
        REQUIRE(round_link.link().close(session::LeaveReason::LEFT) == 0);
        REQUIRE(round_link.closes_transport());

        // Stage MARKER directly in TcpStream's send buffer while writable.
        client.send(MARKER);
        REQUIRE(client.unsent() == MARKER.size());
        CHECK_FALSE(round_link.carry(client));
        CHECK(client.state() == wh::network::StreamState::CLOSED);
        CHECK(client.unsent() == 0);

        std::vector<std::uint8_t> received;
        REQUIRE(until([&] {
            const wh::network::StreamState state = server->update();
            const std::vector<std::uint8_t> chunk = server->take_received();
            received.insert(received.end(), chunk.begin(), chunk.end());
            return state == wh::network::StreamState::CLOSED || state == wh::network::StreamState::FAILED;
        }));
        CHECK_FALSE(saw_marker(received));
    }
}

TEST_CASE("RoundLink::carry forwards bytes arriving during its outbound flush update", "[wormnet]") {
    auto listener = wh::network::TcpListener::open({.address = wh::network::LOOPBACK});
    REQUIRE(listener.has_value());
    const auto endpoint = listener->local_endpoint();
    REQUIRE(endpoint.has_value());
    if (!endpoint.has_value()) {
        return;
    }
    TcpStream sender(std::string(THIS_MACHINE), endpoint->port);
    std::optional<TcpStream> receiver;
    REQUIRE(until([&] {
        sender.update();
        if (!receiver) {
            receiver = listener->accept();
        }
        if (receiver) {
            receiver->update();
        }
        return sender.state() == wh::network::StreamState::OPEN && receiver &&
               receiver->state() == wh::network::StreamState::OPEN;
    }));
    if (!receiver.has_value()) {
        return;
    }
    wh::test::answer_at_once(sender);
    wh::test::answer_at_once(*receiver);
    wh::test::set_receive_buffer(*receiver, 512 * 1024);

    // Queue more than two 65,536-byte read passes so the flush update reads
    // the trailing framed message on the very same carry().
    constexpr std::size_t FRAME_COUNT = 132;
    const std::vector<std::uint8_t> body(1000, 0x3C);
    std::size_t wire_bytes = 0;
    for (std::size_t index = 0; index < FRAME_COUNT; ++index) {
        const auto packet = framing::frame(framing::Channel::GAME, body);
        wire_bytes += packet.size();
        sender.send(packet);
    }
    REQUIRE(wire_bytes > 2 * wh::network::TcpStream::MAX_READ_PER_UPDATE);
    REQUIRE(until([&] {
        sender.update();
        return sender.unsent() == 0;
    }));
    CAPTURE(wh::test::readable_bytes(*receiver), wire_bytes);
    REQUIRE(until([&] { return wh::test::readable_bytes(*receiver) >= wire_bytes; }));

    wh::wormnet::RoundLink round_link(framing::Receiver{framing::Channel::GAME});
    round_link.link().set_round_transport(true);
    const std::array<std::uint8_t, 4> reply = {1, 2, 3, 4};
    REQUIRE(round_link.link().send(reply).has_value());
    CHECK_FALSE(round_link.carry(*receiver));

    std::size_t got_frames = 0;
    while (const auto packet = round_link.link().receive(session::FRAME_CAPACITY)) {
        CHECK(*packet == body);
        ++got_frames;
    }
    CHECK(got_frames == FRAME_COUNT);
}

TEST_CASE("a single RoundLink::carry drains a full 65531-byte reveal before stall timeout", "[wormnet]") {
    constexpr std::size_t NEAR_LIMIT = 65531;
    auto listener = wh::network::TcpListener::open({.address = wh::network::LOOPBACK});
    REQUIRE(listener.has_value());
    const auto endpoint = listener->local_endpoint();
    REQUIRE(endpoint.has_value());
    if (!endpoint.has_value()) {
        return;
    }
    TcpStream client_stream(std::string(THIS_MACHINE), endpoint->port);
    std::optional<TcpStream> host_stream;
    REQUIRE(until([&] {
        client_stream.update();
        if (!host_stream) {
            host_stream = listener->accept();
        }
        if (host_stream) {
            host_stream->update();
        }
        return client_stream.state() == wh::network::StreamState::OPEN && host_stream &&
               host_stream->state() == wh::network::StreamState::OPEN;
    }));
    if (!host_stream.has_value()) {
        return;
    }
    wh::test::answer_at_once(client_stream);
    wh::test::answer_at_once(*host_stream);
    wh::test::set_receive_buffer(*host_stream, 512 * 1024);

    wh::wormnet::RoundLink host_round_link(framing::Receiver{framing::Channel::GAME});
    wh::wormnet::RoundLink client_round_link(framing::Receiver{framing::Channel::GAME});
    const auto host_setup =
        session::Setup::make({.peers = 2, .local = 0, .logic_version = VERSION, .peer_versions = {VERSION, VERSION}},
                             {&host_round_link.link()});
    const auto client_setup =
        session::Setup::make({.peers = 2, .local = 1, .logic_version = VERSION, .peer_versions = {VERSION, VERSION}},
                             {&client_round_link.link()});
    REQUIRE(host_setup.has_value());
    REQUIRE(client_setup.has_value());
    session::Session host(*host_setup);
    session::Session client(*client_setup);
    session::RoundExchangeOptions options;
    options.reveal_timeout_ticks = 500;
    options.team_owners[1] = 1;
    session::RoundExchange host_ex(host, options);
    session::RoundExchange client_ex(client, options);
    host_ex.start_round(0);
    client_ex.start_round(0);

    session::RoundTeamInput team{.team = 2, .frame_count = 1500, .frames = {}};
    std::uint16_t frame_index = 0;
    const auto size_of = [&] {
        return session::encode_round_payload({.round = 0, .teams = {team}}, {.expected_round = 0, .sender_slot = 1})
            .value()
            .size();
    };
    while (size_of() + 72 <= NEAR_LIMIT) {
        session::RoundActionFrame frame;
        frame.frame_index = frame_index++;
        frame.elapsed = frame_index + 1;
        frame.step_state = frame_index % 5;
        frame.pan_threshold = static_cast<std::int32_t>(frame_index * 17U);
        frame.motion_dx = static_cast<std::int32_t>(frame_index * 3U);
        frame.motion_dy = -static_cast<std::int32_t>(frame_index * 2U);
        frame.held = {0x0102030405060708ULL ^ (std::size_t{frame_index} * 0x1111ULL),
                      std::uint64_t{1} << (frame_index % 40)};
        frame.repeated = {std::uint64_t{1} << (frame_index % 60), 0};
        team.frames.push_back(frame);
    }
    const std::size_t min_start = team.frames.size();
    while (size_of() < NEAR_LIMIT) {
        session::RoundActionFrame frame;
        frame.frame_index = frame_index++;
        frame.online = true;
        team.frames.push_back(frame);
    }
    const std::size_t overshoot = size_of() - NEAR_LIMIT;
    for (std::size_t adj = 0; adj < overshoot; ++adj) {
        team.frames.pop_back();
        team.frames.at(min_start + adj).online = false;
        team.frames.at(min_start + adj).elapsed = 1;
    }
    const session::RoundPayload payload{.round = 0, .teams = {std::move(team)}};
    const auto payload_bytes = session::encode_round_payload(payload, {.expected_round = 0, .sender_slot = 1}).value();
    REQUIRE(payload_bytes.size() == NEAR_LIMIT);
    const session::RoundNonce nonce = {0x42};
    const auto chunks = session::chunk_round_reveal(0, nonce, payload_bytes).value();
    REQUIRE(chunks.size() == session::ROUND_MAX_CHUNKS);

    REQUIRE(host_ex.submit_local({}, {.round = 0, .teams = {}}).has_value());
    REQUIRE(client_ex.submit_local(nonce, payload).has_value());
    client_ex.tick();
    REQUIRE(until([&] {
        static_cast<void>(host_round_link.carry(*host_stream));
        static_cast<void>(client_round_link.carry(client_stream));
        host.service();
        client.service();
        host_ex.tick();
        return host_ex.phase() == session::RoundPhase::REVEALING;
    }));

    // Write all 69 reveal chunks (> 65,536 wire bytes) into loopback TCP and
    // wait deterministically via FIONREAD until every byte sits in the host's
    // receive buffer before calling RoundLink::carry() once.
    std::size_t wire_bytes = 0;
    for (const auto& chunk : chunks) {
        const auto wire_packet = session::packet({.slot = 1, .type = session::PacketType::ROUND, .value = 0}, chunk);
        const auto framed_packet = framing::frame(framing::Channel::GAME, wire_packet);
        wire_bytes += framed_packet.size();
        client_stream.send(framed_packet);
    }
    REQUIRE(wire_bytes > wh::network::TcpStream::MAX_READ_PER_UPDATE);
    REQUIRE(until([&] {
        client_stream.update();
        return client_stream.unsent() == 0;
    }));
    CAPTURE(wh::test::readable_bytes(*host_stream), wire_bytes);
    REQUIRE(until([&] { return wh::test::readable_bytes(*host_stream) >= wire_bytes; }));

    CHECK_FALSE(host_round_link.carry(*host_stream));
    for (int pass = 0; pass < 16 && host_ex.phase() == session::RoundPhase::REVEALING; ++pass) {
        const bool had = host.poll_round_now();
        host_ex.tick(0);
        if (!had) {
            break;
        }
    }
    if (host_ex.phase() == session::RoundPhase::REVEALING) {
        host_ex.tick(600);
    }
    CHECK(host_ex.phase() == session::RoundPhase::COMPLETE);
    CHECK(host_ex.result().left_peers.empty());
}
