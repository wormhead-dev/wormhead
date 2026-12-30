// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/network/endpoint.hh>
#include <wh/protocol/commands.hh>
#include <wh/protocol/framing.hh>
#include <wh/protocol/lan/discovery.hh>
#include <wh/protocol/lobby/chat_box.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/session/session.hh>
#include <wh/wormnet/lobby/hosted_lobby.hh>
#include <wh/wormnet/lobby/joined_lobby.hh>
#include <wh/wormnet/lobby/lobby_round.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <support/lobby.hh>
#include <support/loopback_ports.hh>
#include <support/scripted_host.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::protocol::test::FakeSchemes;
using wh::protocol::test::map_name;
using wh::test::until;
using wh::wormnet::ChatKind;
using wh::wormnet::HostedLobby;
using wh::wormnet::HostedLobbyOptions;
using wh::wormnet::JoinedLobby;
using wh::wormnet::JoinedLobbyOptions;
using wh::wormnet::LobbyChatLine;
using wh::wormnet::LobbyPlayer;
using wh::wormnet::LobbyTeamRow;

namespace {

namespace commands = wh::protocol::commands;
namespace framing = wh::protocol::framing;
namespace lobby = wh::protocol::lobby;
namespace session = wh::protocol::session;

constexpr std::string_view THIS_MACHINE = "127.0.0.1";
// A frame of the test's clock: the host's pass runs once a frame.
constexpr std::int64_t FRAME = 10;
// The built-in the host's lobby plays.
constexpr std::int32_t BUILTIN = 5;

// A team of the host's store, by its name alone.
lobby::StoredTeam stored_team(std::string_view name) {
    lobby::StoredTeam team{};
    team[lobby::stored::IN_USE] = 1;
    std::ranges::transform(name, team.begin() + lobby::stored::NAME,
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
    return team;
}

// A game hosted on the local network of this machine, by Ola, and the
// clock the host and the players who join it share.
struct Game {
    FakeSchemes schemes;
    std::uint16_t port = wh::test::free_port();
    std::int64_t now = 0;

    [[nodiscard]] HostedLobbyOptions local_game(std::optional<std::string> password = std::nullopt) const {
        HostedLobbyOptions options;
        options.game.name = "Garden";
        options.game.player = "Ola";
        options.game.game_at = {.address = wh::network::LOOPBACK, .port = port};
        options.lobby.scheme = {.builtin = BUILTIN, .modified = false, .body = {}};
        options.lobby.map.named = map_name("Generated");
        options.lobby.password = std::move(password);
        return options;
    }

    // A join of the game by `nick`, as the local network's list joins it.
    [[nodiscard]] JoinedLobbyOptions join(std::string_view nick,
                                          std::optional<std::string> password = std::nullopt) const {
        return {.address = std::string(THIS_MACHINE),
                .port = port,
                .join = {.nick = std::string(nick),
                         .game_id = std::string(wh::protocol::lan::GAME_ID),
                         .password = std::move(password),
                         .flag = 1,
                         .version = {},
                         .seed = 1}};
    }

    // Frames of the host and the player until `done`. Whether it came.
    [[nodiscard]] bool run(HostedLobby& hosted, JoinedLobby& joined, const std::function<bool()>& done) {
        return until([&] {
            hosted.update(now);
            joined.update(now);
            now += FRAME;
            return done();
        });
    }

    // Frames until the join is in the lobby, or ended.
    [[nodiscard]] bool settle(HostedLobby& hosted, JoinedLobby& joined) {
        return run(hosted, joined,
                   [&] { return joined.step() == lobby::Step::LOBBY || joined.step() == lobby::Step::ENDED; });
    }
};

}  // namespace

TEST_CASE("a player joins a game on the local network, and sees its lobby as the host does", "[wormnet]") {
    Game game;
    HostedLobby hosted(game.local_game(), game.schemes, game.now);
    // A nick with a letter of the code page, typed in UTF-8.
    JoinedLobby joined(game.join("Zoë"), game.schemes, game.now);
    CHECK(joined.players().empty());
    // No scheme until the host's own takes the player in.
    CHECK_FALSE(joined.scheme());
    REQUIRE(game.run(hosted, joined, [&] { return joined.step() == lobby::Step::JOINING; }));
    CHECK_FALSE(joined.scheme());

    REQUIRE(game.settle(hosted, joined));
    REQUIRE(joined.step() == lobby::Step::LOBBY);
    REQUIRE(game.run(hosted, joined, [&] { return joined.players() == hosted.players(); }));
    CHECK(joined.players() == std::vector<LobbyPlayer>{{.nick = "Ola", .host = true, .ready = false},
                                                       {.nick = "Zoë", .host = false, .ready = false}});
    // The host has the nick as WA.exe's players send it.
    const lobby::Host* host = hosted.lobby();
    REQUIRE(host != nullptr);
    CHECK(lobby::row_text(host->rows()[1], lobby::row::NICK) == "Zo\xEB");
    REQUIRE(joined.scheme());
    CHECK(joined.scheme().value().builtin == BUILTIN);
    CHECK(joined.map_name() == "Generated");
    CHECK(joined.teams().empty());

    // The host's lines, to everyone and to the player alone.
    hosted.say("hello");
    lobby::Host* const lobby = hosted.lobby();
    REQUIRE(lobby != nullptr);
    lobby->say_to(1, "PRV:Ola:Zo\xEB:psst");
    REQUIRE(game.run(hosted, joined, [&] { return joined.chat().size() == 2; }));
    CHECK(joined.chat() == std::vector<LobbyChatLine>{
                               {.kind = ChatKind::EVERYONE, .from = "Ola", .to = "", .text = "hello"},
                               {.kind = ChatKind::PRIVATE, .from = "Ola", .to = "", .text = "psst"},
                           });
    CHECK_FALSE(joined.gone());
}

TEST_CASE("the player has the host's WORMHEAD rules, and the new ones as the host changes them", "[wormnet]") {
    Game game;
    const std::vector<std::uint8_t> first{1};
    const std::vector<std::uint8_t> second{1, 2, 3};
    HostedLobbyOptions options = game.local_game();
    options.lobby.wormhead_rules = first;
    HostedLobby hosted(std::move(options), game.schemes, game.now);
    JoinedLobbyOptions join = game.join("Ewa");
    join.join.plays_wormhead_rules = [](std::span<const std::uint8_t>) { return true; };
    JoinedLobby joined(std::move(join), game.schemes, game.now);
    CHECK(joined.wormhead_rules().empty());
    REQUIRE(game.settle(hosted, joined));
    REQUIRE(joined.step() == lobby::Step::LOBBY);
    CHECK(joined.wormhead_rules() == first);

    REQUIRE(hosted.set_wormhead_rules(second));
    REQUIRE(game.run(hosted, joined, [&] { return joined.wormhead_rules() == second; }));
}

TEST_CASE("the player sees the host's teams, its scheme and whether it changed, and its map's name in UTF-8",
          "[wormnet]") {
    Game game;
    HostedLobbyOptions options = game.local_game();
    // A name with a letter of the code page, as the lobby sends it.
    options.lobby.map.named = lobby::named_map("B\xF3r", false);
    HostedLobby hosted(std::move(options), game.schemes, game.now);
    JoinedLobby joined(game.join("Ewa"), game.schemes, game.now);
    REQUIRE(game.settle(hosted, joined));
    REQUIRE(joined.step() == lobby::Step::LOBBY);
    REQUIRE(game.run(hosted, joined, [&] { return joined.map_name() == "B\u00f3r"; }));
    REQUIRE(joined.scheme());
    CHECK(joined.scheme().value().builtin == BUILTIN);
    CHECK_FALSE(joined.scheme().value().modified);

    REQUIRE(hosted.bring_team(0, stored_team("Robaki")));
    lobby::Host* const host = hosted.lobby();
    REQUIRE(host != nullptr);
    REQUIRE(host->set_scheme({.builtin = 7, .modified = true, .body = {}}));
    REQUIRE(game.run(hosted, joined, [&] { return joined.scheme().value().modified && !joined.teams().empty(); }));
    CHECK(joined.scheme().value().builtin == 7);
    CHECK(joined.teams() == hosted.teams());
    const std::vector<LobbyTeamRow> teams = joined.teams();
    REQUIRE(teams.size() == 1);
    CHECK(teams.front().name == "Robaki");
    CHECK(teams.front().owner == "Ola");
}

TEST_CASE("the player brings its teams in, one at a time, and takes back the one it clicks", "[wormnet]") {
    Game game;
    HostedLobby hosted(game.local_game(), game.schemes, game.now);
    JoinedLobby joined(game.join("Ewa"), game.schemes, game.now);
    REQUIRE(game.settle(hosted, joined));
    REQUIRE(joined.step() == lobby::Step::LOBBY);
    REQUIRE(hosted.bring_team(0, stored_team("Robaki")));

    REQUIRE(joined.bring_team(3, stored_team("Krety")));
    CHECK(joined.team_on_its_way());
    CHECK_FALSE(joined.bring_team(4, stored_team("Mrowki")));
    REQUIRE(game.run(hosted, joined, [&] { return !joined.team_on_its_way(); }));
    REQUIRE(joined.bring_team(4, stored_team("Mrowki")));
    REQUIRE(game.run(hosted, joined, [&] { return hosted.teams().size() == 3 && joined.teams() == hosted.teams(); }));
    CHECK_FALSE(joined.team_refused());
    const std::vector<LobbyTeamRow> teams = joined.teams();
    CHECK(teams[1].name == "Krety");
    CHECK(teams[1].owner == "Ewa");
    CHECK(teams[2].name == "Mrowki");
    CHECK(teams[2].owner == "Ewa");

    // A place past the team file's, and a name in the game.
    constexpr std::size_t PAST_THE_FILE = 256;
    CHECK_FALSE(joined.bring_team(PAST_THE_FILE, stored_team("Zuki")));
    CHECK_FALSE(joined.bring_team(5, stored_team("Robaki")));

    // The host's team isn't the player's; of its own, the one clicked goes.
    CHECK_FALSE(joined.take_back_team(teams[0].slot));
    REQUIRE(joined.take_back_team(teams[2].slot));
    REQUIRE(game.run(hosted, joined, [&] { return hosted.teams().size() == 2 && joined.teams() == hosted.teams(); }));
    CHECK(hosted.teams()[1].name == "Krety");

    // The host's own team of the name comes first.
    REQUIRE(joined.bring_team(5, stored_team("Zuki")));
    REQUIRE(hosted.bring_team(1, stored_team("Zuki")));
    REQUIRE(game.run(hosted, joined, [&] { return !joined.team_on_its_way(); }));
    CHECK(joined.team_refused());
    CHECK(hosted.teams().size() == 3);
}

TEST_CASE("the player says its lines in UTF-8, to everyone, to one player and as actions, and sees its own",
          "[wormnet]") {
    Game game;
    HostedLobby hosted(game.local_game(), game.schemes, game.now);
    JoinedLobby joined(game.join("Zo\u00eb"), game.schemes, game.now);
    REQUIRE(game.settle(hosted, joined));
    REQUIRE(joined.step() == lobby::Step::LOBBY);

    CHECK_FALSE(joined.say("\u00e9t\u00e9"));
    CHECK_FALSE(joined.say("/me waves"));
    CHECK_FALSE(joined.say("/msg Ola psst"));
    // A command the box answers itself, and an empty line, say nothing.
    CHECK_FALSE(joined.say("/time"));
    CHECK_FALSE(joined.say(""));
    // The player's own show at once: its line to one player marked with whom
    // it went to.
    CHECK(joined.chat() == std::vector<LobbyChatLine>{
                               {.kind = ChatKind::EVERYONE, .from = "Zo\u00eb", .to = "", .text = "\u00e9t\u00e9"},
                               {.kind = ChatKind::ACTION, .from = "Zo\u00eb", .to = "", .text = "Zo\u00eb waves"},
                               {.kind = ChatKind::SENT_PRIVATE, .from = "Zo\u00eb", .to = "Ola", .text = "psst"},
                           });
    REQUIRE(game.run(hosted, joined, [&] { return hosted.chat().size() == 3; }));
    CHECK(hosted.chat() == std::vector<LobbyChatLine>{
                               {.kind = ChatKind::EVERYONE, .from = "Zo\u00eb", .to = "", .text = "\u00e9t\u00e9"},
                               {.kind = ChatKind::ACTION, .from = "Zo\u00eb", .to = "", .text = "Zo\u00eb waves"},
                               {.kind = ChatKind::PRIVATE, .from = "Zo\u00eb", .to = "", .text = "psst"},
                           });

    // The box takes 500 bytes.
    CHECK_FALSE(joined.say(std::string(lobby::CHAT_BOX_LENGTH + 1, 'a')));
    CHECK(joined.chat().back().text == std::string(lobby::CHAT_BOX_LENGTH, 'a'));
}

TEST_CASE("the player's ready switch turns over once the host took the press before", "[wormnet]") {
    Game game;
    HostedLobby hosted(game.local_game(), game.schemes, game.now);
    JoinedLobby joined(game.join("Ewa"), game.schemes, game.now);
    REQUIRE(game.settle(hosted, joined));
    // No team in the game: no ready.
    CHECK_FALSE(joined.ready_takes());
    CHECK_FALSE(joined.press_ready());
    REQUIRE(hosted.bring_team(0, stored_team("Robaki")));
    REQUIRE(game.run(hosted, joined, [&] { return joined.ready_takes(); }));

    REQUIRE(joined.press_ready());
    CHECK_FALSE(joined.ready_takes());
    REQUIRE(game.run(hosted, joined, [&] { return joined.own_ready(); }));
    CHECK(hosted.players()[1].ready);
    REQUIRE(joined.press_ready());
    REQUIRE(game.run(hosted, joined, [&] { return !joined.own_ready() && !hosted.players()[1].ready; }));
    CHECK_FALSE(joined.start_pending());
}

TEST_CASE("a player's /afk makes it ready whenever the host is, and says nothing of it, until it types again",
          "[wormnet]") {
    Game game;
    HostedLobby hosted(game.local_game(), game.schemes, game.now);
    JoinedLobby joined(game.join("Ewa"), game.schemes, game.now);
    REQUIRE(game.settle(hosted, joined));
    REQUIRE(hosted.bring_team(0, stored_team("Robaki")));
    REQUIRE(game.run(hosted, joined, [&] { return joined.ready_takes(); }));

    CHECK(joined.say("/AFK back soon"));
    CHECK(joined.away());
    CHECK_FALSE(joined.own_ready());
    REQUIRE(hosted.press_ready());
    REQUIRE(game.run(hosted, joined, [&] { return hosted.players()[1].ready; }));
    CHECK(joined.own_ready());
    CHECK(joined.chat().empty());
    CHECK(hosted.chat().empty());

    // Typing ends it, and the ready stays.
    joined.come_back();
    CHECK_FALSE(joined.away());
    CHECK(joined.own_ready());
}

TEST_CASE("a start while the player isn't ready waits for its ready, which starts the game here too", "[wormnet]") {
    // The app's own host starts only with every player ready: a host the
    // test plays sends the start.
    wh::test::ScriptedHost host("Ola", "Ewa");
    FakeSchemes schemes;
    std::int64_t now = 0;
    JoinedLobby joined(
        {.address = std::string(THIS_MACHINE),
         .port = host.port(),
         .join = {.nick = "Ewa", .game_id = "42", .password = std::nullopt, .flag = 1, .version = {}, .seed = 1}},
        schemes, now);
    const auto run = [&](const std::function<bool()>& done) {
        return until([&] {
            host.update();
            joined.update(now);
            now += FRAME;
            return done();
        });
    };
    REQUIRE(run([&] { return joined.step() == lobby::Step::LOBBY; }));
    CHECK_FALSE(joined.start_pending());

    host.send(lobby::start_game({.seed = 9, .logic_version = 500}));
    REQUIRE(run([&] { return joined.start_pending(); }));
    CHECK(joined.step() == lobby::Step::LOBBY);
    CHECK(joined.ready_takes());
    REQUIRE(joined.press_ready());
    CHECK(joined.end() == lobby::End::STARTED);
    CHECK_FALSE(joined.start_pending());
}

TEST_CASE("a join the host turns away ends with why, and its connection closes", "[wormnet]") {
    Game game;
    HostedLobby hosted(game.local_game(), game.schemes, game.now);
    // On one computer, with the host's own name.
    JoinedLobby joined(game.join("Ola"), game.schemes, game.now);

    REQUIRE(game.settle(hosted, joined));
    CHECK(joined.end() == lobby::End::NICK_REFUSED);
    REQUIRE(game.run(hosted, joined, [&] { return joined.gone(); }));
    CHECK(hosted.players().size() == 1);
}

TEST_CASE(
    "a game with a password takes a player who gives it, in UTF-8, as it joins or as the host asks, and turns away the "
    "others",
    "[wormnet]") {
    Game game;
    HostedLobby hosted(game.local_game("Caf\u00e9"), game.schemes, game.now);

    SECTION("the password") {
        JoinedLobby joined(game.join("Ewa", "Caf\u00e9"), game.schemes, game.now);
        REQUIRE(game.settle(hosted, joined));
        CHECK(joined.step() == lobby::Step::LOBBY);
    }

    SECTION("another") {
        JoinedLobby joined(game.join("Ewa", "Cafe"), game.schemes, game.now);
        REQUIRE(game.settle(hosted, joined));
        CHECK(joined.end() == lobby::End::WRONG_PASSWORD);
    }

    SECTION("none, and then the password as the host asks") {
        JoinedLobby joined(game.join("Ewa"), game.schemes, game.now);
        REQUIRE(game.run(hosted, joined, [&] { return joined.password_asked(); }));
        joined.give_password("");
        CHECK(joined.password_asked());
        CHECK_FALSE(joined.password_sent());
        joined.give_password("Caf\u00e9");
        CHECK_FALSE(joined.password_asked());
        CHECK(joined.password_sent());
        REQUIRE(game.settle(hosted, joined));
        CHECK(joined.step() == lobby::Step::LOBBY);
        CHECK_FALSE(joined.password_sent());
    }

    SECTION("none, and then another as the host asks") {
        JoinedLobby joined(game.join("Ewa"), game.schemes, game.now);
        REQUIRE(game.run(hosted, joined, [&] { return joined.password_asked(); }));
        joined.give_password("Cafe");
        REQUIRE(game.settle(hosted, joined));
        CHECK(joined.end() == lobby::End::WRONG_PASSWORD);
    }

    SECTION("none, and none given in 30 s") {
        JoinedLobby joined(game.join("Ewa"), game.schemes, game.now);
        REQUIRE(game.run(hosted, joined, [&] { return joined.password_asked(); }));
        REQUIRE(joined.password_deadline());
        CHECK(joined.password_deadline().value() <= game.now + lobby::PASSWORD_TIMEOUT);
        game.now = joined.password_deadline().value();
        REQUIRE(game.settle(hosted, joined));
        CHECK(joined.end() == lobby::End::PASSWORD_TIMED_OUT);
        REQUIRE(game.run(hosted, joined, [&] { return hosted.players().size() == 1 && joined.gone(); }));
    }
}

TEST_CASE("a player who leaves is taken out of the host's lobby", "[wormnet]") {
    Game game;
    HostedLobby hosted(game.local_game(), game.schemes, game.now);
    JoinedLobby joined(game.join("Ewa"), game.schemes, game.now);
    REQUIRE(game.settle(hosted, joined));
    REQUIRE(game.run(hosted, joined, [&] { return hosted.players().size() == 2; }));

    joined.leave();
    REQUIRE(game.run(hosted, joined, [&] { return joined.gone() && hosted.players().size() == 1; }));
    CHECK(joined.end() == lobby::End::LEFT);
}

TEST_CASE("a game its host closes ends the join", "[wormnet]") {
    Game game;
    HostedLobby hosted(game.local_game(), game.schemes, game.now);
    JoinedLobby joined(game.join("Ewa"), game.schemes, game.now);
    REQUIRE(game.settle(hosted, joined));
    REQUIRE(joined.step() == lobby::Step::LOBBY);

    hosted.close();
    REQUIRE(game.run(hosted, joined, [&] { return joined.step() == lobby::Step::ENDED; }));
    CHECK(joined.end() == lobby::End::CONNECTION_LOST);
    CHECK(joined.gone());
    // The player was in: the scheme the host played stays.
    CHECK(joined.scheme());
}

TEST_CASE("a player the host turns out reads its word before the close that follows it", "[wormnet]") {
    Game game;
    HostedLobby hosted(game.local_game(), game.schemes, game.now);
    JoinedLobby joined(game.join("Ewa"), game.schemes, game.now);
    REQUIRE(game.settle(hosted, joined));
    REQUIRE(game.run(hosted, joined, [&] { return hosted.players().size() == 2; }));

    // The host says the game closed and closes the connection in one pass;
    // its frames alone run until both are on their way.
    lobby::Host* const host = hosted.lobby();
    REQUIRE(host != nullptr);
    host->kick(1);
    constexpr int HOST_FRAMES = 5;
    for (int frame = 0; frame < HOST_FRAMES; ++frame) {
        hosted.update(game.now);
        game.now += FRAME;
    }
    REQUIRE(hosted.players().size() == 1);

    // The player's frames, until the join ends: the first that has anything
    // has the word and the close, which loopback brings together, and the
    // word counts.
    REQUIRE(until([&] {
        joined.update(game.now);
        return joined.step() == lobby::Step::ENDED;
    }));
    CHECK(joined.end() == lobby::End::GAME_CLOSED);
}

TEST_CASE("a game nobody hosts any more ends the join as WA.exe's would", "[wormnet]") {
    Game game;
    JoinedLobby joined(game.join("Ewa"), game.schemes, game.now);
    REQUIRE(until([&] {
        joined.update(game.now);
        game.now += FRAME;
        return joined.step() == lobby::Step::ENDED;
    }));
    CHECK(joined.end() == lobby::End::TIMED_OUT);
    CHECK(joined.gone());
}

namespace {

// A game a test's host plays, joined by Ewa from WormNET's list or by
// `game_id`, and the round its host starts: the player's ready puts it in.
struct ScriptedGame {
    explicit ScriptedGame(std::string_view game_id = "42")
        : joined({.address = std::string(THIS_MACHINE),
                  .port = host.port(),
                  .join = {.nick = "Ewa",
                           .game_id = std::string(game_id),
                           .password = std::nullopt,
                           .flag = 1,
                           .version = {},
                           .seed = 1}},
                 schemes, now) {}

    wh::test::ScriptedHost host{"Ola", "Ewa"};
    FakeSchemes schemes;
    std::int64_t now = 0;
    JoinedLobby joined;

    [[nodiscard]] bool run(const std::function<bool()>& done) {
        return until([&] {
            host.update();
            joined.update(now);
            now += FRAME;
            return done();
        });
    }

    // The host sends the lobby `messages`, then starts with seed 9 at version
    // 500, and the player is in the round. Whether it came.
    [[nodiscard]] bool start(std::span<const std::vector<std::uint8_t>> messages = {}) {
        if (!run([&] { return joined.step() == lobby::Step::LOBBY; })) {
            return false;
        }

        for (const std::vector<std::uint8_t>& message : messages) {
            host.send(message);
        }

        host.send(lobby::start_game({.seed = 9, .logic_version = 500}));
        return run([&] { return joined.start_pending(); }) && joined.press_ready() &&
               run([&] { return joined.round() != nullptr; });
    }

    // The same with the player ready before the host starts. Whether the
    // round came.
    [[nodiscard]] bool start_ready() {
        if (!run([&] { return joined.ready_takes(); }) || !joined.press_ready()) {
            return false;
        }

        host.send(lobby::ready_flag({.ready = 1, .row = wh::test::ScriptedHost::PLAYER_ROW}));
        if (!run([&] { return joined.own_ready(); })) {
            return false;
        }

        host.send(lobby::start_game({.seed = 9, .logic_version = 500}));
        return run([&] { return joined.round() != nullptr; });
    }
};

// The round's session on the player's machine, over the round's link.
std::unique_ptr<session::Session> player_session(const wh::wormnet::LobbyRound& round) {
    auto setup = session::Setup::make(
        {.peers = 2, .local = 1, .logic_version = 500, .peer_versions = {500, 500}, .frame_capacity = 1017},
        round.links);
    REQUIRE(setup.has_value());
    return std::make_unique<session::Session>(std::move(setup).value());
}

struct Framed {
    framing::Channel channel{};
    std::vector<std::uint8_t> body;
};

// The messages the host had, in order.
std::vector<Framed> framed(const std::vector<std::uint8_t>& received) {
    std::vector<Framed> found;
    for (std::size_t at = 0; at + framing::HEADER_SIZE <= received.size();) {
        const std::size_t length = std::size_t{received[at + 2]} | (std::size_t{received[at + 3]} << 8U);
        const std::size_t end = std::min(at + std::max(length, framing::HEADER_SIZE), received.size());
        found.push_back({.channel = static_cast<framing::Channel>(received[at]),
                         .body = {received.begin() + static_cast<std::ptrdiff_t>(at + framing::HEADER_SIZE),
                                  received.begin() + static_cast<std::ptrdiff_t>(end)}});
        at = end;
    }
    return found;
}

bool has_message_on(const std::vector<std::uint8_t>& received, framing::Channel channel) {
    return std::ranges::contains(framed(received), channel, &Framed::channel);
}

bool has_lobby_message(const std::vector<std::uint8_t>& received, const std::vector<std::uint8_t>& message) {
    return std::ranges::any_of(framed(received), [&](const Framed& one) {
        return one.channel == framing::Channel::LOBBY && one.body == message;
    });
}

}  // namespace

TEST_CASE("the round the host started plays on the join's connection, from the lobby's tables", "[wormnet]") {
    ScriptedGame game;
    const std::vector<std::vector<std::uint8_t>> map{lobby::map_descriptor(lobby::named_map("Cavern", true))};
    REQUIRE(game.start(map));
    const wh::wormnet::LobbyRound& round = *game.joined.round();

    const auto& choices = round.choices;
    CHECK(choices.local_slot == wh::test::ScriptedHost::PLAYER_ROW);
    CHECK(choices.local_name == "Ewa");
    CHECK(choices.seed == 9);
    CHECK(choices.logic_version == 500);
    CHECK(choices.from_wormnet);
    CHECK(lobby::row_text(choices.players.at(1), lobby::row::NICK) == "Ewa");
    CHECK(choices.teams.at(0)[lobby::team::ACTIVE] == 1);
    CHECK(choices.builtin_scheme == BUILTIN);
    CHECK(choices.scheme == game.schemes.builtin(BUILTIN).value());
    CHECK(choices.map_name == "Cavern");
    CHECK(choices.map_flag);
    CHECK(choices.map_thm.empty());
    CHECK_FALSE(round.next_round);
    REQUIRE(round.links.size() == 1);

    // The connection stays open through the round: the round's session sends
    // on it, on the game's channel.
    const std::unique_ptr<session::Session> online = player_session(round);
    commands::Command frame;
    frame.id = commands::Id::FRAME_END;
    std::deque<commands::Command> queue{frame};
    REQUIRE(online->flush(queue));
    online->drain_now();
    REQUIRE(game.run([&] { return has_message_on(game.host.received, framing::Channel::GAME); }));
    CHECK_FALSE(game.host.player_closed());
}

TEST_CASE("a round of a game on the local network is played on the map file its host sent", "[wormnet]") {
    ScriptedGame game(wh::protocol::lan::GAME_ID);
    const std::vector<std::uint8_t> file{1, 0, 0, 0, 'm', 'a', 'p'};
    const std::vector<std::vector<std::uint8_t>> map{lobby::map_file(file)};
    REQUIRE(game.start(map));

    const auto& choices = game.joined.round()->choices;
    CHECK_FALSE(choices.from_wormnet);
    CHECK(choices.map_thm == file);
    CHECK(choices.map_name.empty());
}

TEST_CASE("after the round the lobby takes the connection back, with what came for it meanwhile", "[wormnet]") {
    ScriptedGame game;
    REQUIRE(game.start_ready());
    {
        const std::unique_ptr<session::Session> online = player_session(*game.joined.round());
        // A line the host's chat sent during the round, which the lobby's
        // stream keeps for after it.
        // The stream answers it with the notice that the connection is in
        // the game.
        game.host.send(lobby::chat("GRP:Ola:ALL:Good game"));
        REQUIRE(game.run([&] {
            online->service();
            return has_message_on(game.host.received, framing::Channel::WRONG_CHANNEL);
        }));
    }

    game.joined.round_played({.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true}, game.now);
    CHECK(game.joined.round() == nullptr);
    CHECK(game.joined.step() == lobby::Step::END_SCREEN);
    // The end screen shows the host's scheme still.
    CHECK(game.joined.scheme());
    REQUIRE(game.run([&] {
        return std::ranges::contains(
            game.joined.chat(),
            LobbyChatLine{.kind = ChatKind::EVERYONE, .from = "Ola", .to = {}, .text = "Good game"});
    }));

    // The host hears who won, on the lobby's channel, and its lobby's
    // messages after the round reach the player.
    REQUIRE(game.run(
        [&] { return has_lobby_message(game.host.received, lobby::word_message(lobby::Opcode::ROUND_WINNER, 0)); }));
    game.host.send(lobby::chat("GRP:Ola:ALL:Once more"));
    REQUIRE(game.run([&] {
        return std::ranges::contains(
            game.joined.chat(),
            LobbyChatLine{.kind = ChatKind::EVERYONE, .from = "Ola", .to = {}, .text = "Once more"});
    }));
}

TEST_CASE("what the round's session sent last goes out before the lobby takes the connection back", "[wormnet]") {
    ScriptedGame game;
    REQUIRE(game.start());
    {
        const std::unique_ptr<session::Session> online = player_session(*game.joined.round());
        commands::Command frame;
        frame.id = commands::Id::FRAME_END;
        std::deque<commands::Command> queue{frame};
        REQUIRE(online->flush(queue));
        online->drain_now();
    }

    game.joined.round_played({.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true}, game.now);
    REQUIRE(game.run([&] { return has_message_on(game.host.received, framing::Channel::GAME); }));
}

TEST_CASE("a round that didn't end ends the join, and its connection closes", "[wormnet]") {
    ScriptedGame game;
    REQUIRE(game.start());
    game.joined.round_played({}, game.now);
    CHECK(game.joined.end() == lobby::End::ROUND_UNFINISHED);
    REQUIRE(game.run([&] { return game.joined.gone() && game.host.player_closed(); }));
}

TEST_CASE("a connection lost during the round is the round's link's, then the lobby's", "[wormnet]") {
    ScriptedGame game;
    REQUIRE(game.start());
    session::Link& link = *game.joined.round()->links.front();
    game.host.close();
    REQUIRE(game.run([&] { return !link.connected(); }));

    // The round ended for the player; the lobby learns of the loss after it.
    game.joined.round_played({.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true}, game.now);
    CHECK(game.joined.end() == lobby::End::CONNECTION_LOST);
    REQUIRE(game.run([&] { return game.joined.gone(); }));
}
