// SPDX-License-Identifier: GPL-3.0-or-later
#include <breaking_server.hh>
#include <lan_games.hh>
#include <server/http_fetch.hh>
#include <server/server_games.hh>

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/protocol/lan/discovery.hh>
#include <wh/protocol/wormnet/browse.hh>
#include <wh/protocol/wormnet/http.hh>
#include <wh/protocol/wormnet/irc.hh>
#include <wh/wormnet/game_list.hh>
#include <wh/wormnet/listed_game.hh>
#include <wh/wormnet/server/listed_room.hh>

#include <support/fake_lan_host.hh>
#include <support/fake_wormnet.hh>
#include <support/loopback_ports.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::test::FakeLanHost;
using wh::test::FakeWormnet;
using wh::test::free_port;
using wh::wormnet::GameList;
using wh::wormnet::GameListOptions;
using wh::wormnet::ListedGame;
using wh::wormnet::ListedRoom;
using wh::wormnet::ListStatus;

namespace {

namespace lan = wh::protocol::lan;

// 1686588496 is a game's type with the country "PL".
constexpr std::string_view OPEN_GAMES =
    "HTTP/1.1 200 OK\r\n\r\n"
    "<GAMELISTSTART>\r\n"
    "<GAME Normal\xA0game Olek 10.0.0.7:17015 49 1 0 3401 1686588496><BR>\r\n"
    "<GAME Pass\xA0me J\xF3zek 10.0.0.8 37 1 1 3407 0><BR>\r\n"
    "<GAMELISTEND>\r\n";
constexpr std::string_view ROPE_GAMES =
    "HTTP/1.1 200 OK\r\n\r\n"
    "<GAMELISTSTART>\r\n"
    "<GAME Rope\xA0race Skipper 1.2.3.4 37 1 0 3405 1686588496><BR>\r\n"
    "<GAMELISTEND>\r\n";
constexpr std::string_view BROKEN_PAGE = "HTTP/1.1 500 Internal Server Error\r\n\r\n";
// The two open games, and two WA.exe wouldn't join: their joinable field
// is not 1. And the rope race, started.
constexpr std::string_view OPEN_AND_STARTED_GAMES =
    "HTTP/1.1 200 OK\r\n\r\n"
    "<GAMELISTSTART>\r\n"
    "<GAME Normal\xA0game Olek 10.0.0.7:17015 49 1 0 3401 1686588496><BR>\r\n"
    "<GAME Started Ola 10.0.0.9 37 0 0 3410 0><BR>\r\n"
    "<GAME Pass\xA0me J\xF3zek 10.0.0.8 37 1 1 3407 0><BR>\r\n"
    "<GAME Odd Ewa 10.0.0.10 37 2 0 3411 0><BR>\r\n"
    "<GAMELISTEND>\r\n";
constexpr std::string_view STARTED_ROPE_GAME =
    "HTTP/1.1 200 OK\r\n\r\n"
    "<GAMELISTSTART>\r\n"
    "<GAME Rope\xA0race Skipper 1.2.3.4 37 0 0 3405 1686588496><BR>\r\n"
    "<GAMELISTEND>\r\n";

ListedGame normal_game() {
    return {.name = "Normal game",
            .host = "Olek",
            .channel = "#AnythingGoes",
            .topic = "Open games",
            .country = "PL",
            .password = false,
            .local_network = false,
            .address = "10.0.0.7",
            .port = 17015,
            .id = 3401};
}

ListedGame password_game() {
    return {.name = "Pass me",
            .host = "J\xC3\xB3zek",
            .channel = "#AnythingGoes",
            .topic = "Open games",
            .country = "",
            .password = true,
            .local_network = false,
            .address = "10.0.0.8",
            .port = 17011,
            .id = 3407};
}

ListedGame rope_game() {
    return {.name = "Rope race",
            .host = "Skipper",
            .channel = "#RopersHeaven",
            .topic = "Ropes only",
            .country = "PL",
            .password = false,
            .local_network = false,
            .address = "1.2.3.4",
            .port = 17011,
            .id = 3405};
}

ListedGame garden_game(std::uint16_t port = lan::DEFAULT_GAME_PORT) {
    return {.name = "Garden",
            .host = "Ola",
            .channel = "",
            .topic = "",
            .country = "",
            .password = true,
            .local_network = true,
            .address = "127.0.0.1",
            .port = port,
            .id = 0};
}

// A WormNET and a game on the local network for a list to read, and the
// list's clock.
struct World {
    FakeWormnet wormnet;
    FakeLanHost host{{.name = "Garden", .host = "Ola", .password = true, .joinable = true}};
    std::int64_t now = 0;

    [[nodiscard]] GameListOptions options() const {
        return {.host = "127.0.0.1", .port = wormnet.port(), .name = "Skipper", .local_query = host.at()};
    }

    // Frames of the list and the servers until `done`. Whether it came.
    [[nodiscard]] bool run(GameList& list, const std::function<bool()>& done) {
        return wh::test::until([&] {
            wormnet.update();
            host.update();
            list.update(now);
            return done();
        });
    }

    // Frames until the read that runs has ended.
    [[nodiscard]] bool read(GameList& list) {
        return run(list, [&] { return list.status() != ListStatus::CONNECTING && !list.reading(); });
    }
};

}  // namespace

TEST_CASE("each room lists its own games, the newest first, and every game is in one list too", "[wormnet]") {
    World world;
    world.host.answering = false;
    world.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    world.wormnet.game_lists["RopersHeaven"] = ROPE_GAMES;

    GameList list(world.options());
    CHECK(list.status() == ListStatus::CONNECTING);
    CHECK_FALSE(list.reading());
    CHECK(list.read_at() == -1);
    CHECK(list.rooms().empty());
    CHECK(list.games().empty());

    world.now = 1000;
    REQUIRE(world.run(list, [&] { return list.reading(); }));
    CHECK(list.status() == ListStatus::CONNECTING);
    REQUIRE(world.read(list));

    CHECK(list.status() == ListStatus::UP);
    CHECK(list.server_message().empty());
    CHECK(list.read_at() == 1000);
    CHECK(list.next_read() == 1000 + wh::protocol::wormnet::GAME_LIST_INTERVAL);
    // The rooms by the icon each topic names, then in the server's order.
    CHECK(list.rooms() ==
          std::vector<ListedRoom>{
              {.name = "#AnythingGoes",
               .topic = "Open games",
               .players = 27,
               .games = {password_game(), normal_game()},
               .read = true},
              {.name = "#RopersHeaven", .topic = "Ropes only", .players = 11, .games = {rope_game()}, .read = true}});
    CHECK(list.games() == std::vector<ListedGame>{password_game(), normal_game(), rope_game()});
    CHECK(list.local_games().empty());

    // The chat server saw the nick made of the player's name, and was left.
    REQUIRE(world.run(list, [&] { return std::ranges::contains(world.wormnet.chat_lines, "QUIT"); }));
    CHECK(std::ranges::contains(world.wormnet.chat_lines, "NICK Skipper"));
    CHECK(world.wormnet.logins == 1);
    CHECK(world.wormnet.game_lists_asked == 2);
}

TEST_CASE("a room with no games is listed, and one whose games were never read says so", "[wormnet]") {
    World world;
    world.host.answering = false;
    world.wormnet.channels =
        ":s 322 Worm #AnythingGoes 27 :00 Open games\r\n"
        ":s 322 Worm #Help 4 :02 Ask here\r\n"
        ":s 322 Worm #PartyTime 9 :Parties\r\n";
    world.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    world.wormnet.game_lists["PartyTime"] = BROKEN_PAGE;

    GameList list(world.options());
    REQUIRE(world.read(list));
    CHECK(list.status() == ListStatus::UP);
    // A topic that names no icon is icon 0, so its room comes before #Help.
    CHECK(list.rooms() ==
          std::vector<ListedRoom>{{.name = "#AnythingGoes",
                                   .topic = "Open games",
                                   .players = 27,
                                   .games = {password_game(), normal_game()},
                                   .read = true},
                                  {.name = "#PartyTime", .topic = "Parties", .players = 9, .games = {}, .read = false},
                                  {.name = "#Help", .topic = "Ask here", .players = 4, .games = {}, .read = true}});
    CHECK(list.games() == std::vector<ListedGame>{password_game(), normal_game()});
}

TEST_CASE("a WormNET game WA.exe wouldn't join, as one that started, is left out of its room", "[wormnet]") {
    World world;
    world.host.answering = false;
    world.wormnet.game_lists["AnythingGoes"] = OPEN_AND_STARTED_GAMES;
    world.wormnet.game_lists["RopersHeaven"] = STARTED_ROPE_GAME;

    GameList list(world.options());
    REQUIRE(world.read(list));
    CHECK(list.rooms() ==
          std::vector<ListedRoom>{
              {.name = "#AnythingGoes",
               .topic = "Open games",
               .players = 27,
               .games = {password_game(), normal_game()},
               .read = true},
              {.name = "#RopersHeaven", .topic = "Ropes only", .players = 11, .games = {}, .read = true}});
    CHECK(list.games() == std::vector<ListedGame>{password_game(), normal_game()});
}

TEST_CASE("a game on the local network comes first", "[wormnet]") {
    World world;
    world.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    world.host.game.port = 17020;
    // What is no game's record is passed over.
    world.host.noisy = true;

    GameList list(world.options());
    REQUIRE(world.run(list, [&] { return list.games().size() == 3; }));
    CHECK(list.games() == std::vector<ListedGame>{garden_game(17020), password_game(), normal_game()});
    CHECK(std::ranges::equal(list.local_games(), std::vector<ListedGame>{garden_game(17020)}));
}

TEST_CASE("a local game that starts, or whose host answers no more, leaves the list", "[wormnet]") {
    World world;
    GameList list(world.options());
    REQUIRE(world.run(list, [&] { return !list.games().empty(); }));
    CHECK(list.games() == std::vector<ListedGame>{garden_game()});

    // The next query's answer says the game has started.
    world.host.game.joinable = false;
    world.now += lan::QUERY_INTERVAL_MS;
    REQUIRE(world.run(list, [&] { return list.games().empty(); }));

    // Back in its lobby, with another name.
    world.host.game.joinable = true;
    world.host.game.name = "Garden again";
    world.now += lan::QUERY_INTERVAL_MS;
    REQUIRE(world.run(list, [&] { return !list.games().empty(); }));
    CHECK(list.games().front().name == "Garden again");

    world.host.game.name = "Garden";
    world.now += lan::QUERY_INTERVAL_MS;
    REQUIRE(world.run(list, [&] { return list.games().front().name == "Garden"; }));

    // The host is gone: its game stays for three queries.
    const std::int64_t seen = world.now;
    world.host.answering = false;
    const int asked = world.host.queries;
    world.now = seen + wh::wormnet::LAN_GAME_KEPT - 1;
    REQUIRE(world.run(list, [&] { return world.host.queries > asked; }));
    CHECK(list.games().size() == 1);
    world.now = seen + wh::wormnet::LAN_GAME_KEPT;
    list.update(world.now);
    CHECK(list.games().empty());
    CHECK(list.local_games().empty());
}

TEST_CASE("a server nobody runs leaves the local games, and is asked again a minute later", "[wormnet]") {
    World world;
    GameListOptions options = world.options();
    options.port = free_port();

    GameList list(options);
    REQUIRE(world.run(list, [&] { return list.status() == ListStatus::UNREACHABLE && !list.games().empty(); }));
    CHECK(list.games() == std::vector<ListedGame>{garden_game()});
    CHECK(list.read_at() == -1);
    CHECK(list.next_read() == wh::protocol::wormnet::GAME_LIST_INTERVAL);
    CHECK(world.wormnet.logins == 0);

    // The read a minute later may start and end within one frame, as the
    // connection is refused at once: it is known by the read after it.
    world.now = wh::protocol::wormnet::GAME_LIST_INTERVAL;
    REQUIRE(world.run(list, [&] { return list.next_read() == 2 * wh::protocol::wormnet::GAME_LIST_INTERVAL; }));
    CHECK_FALSE(list.reading());
    CHECK(list.status() == ListStatus::UNREACHABLE);
}

TEST_CASE("a server that went takes its games with it at the next read, however fast that read fails", "[wormnet]") {
    // One channel, so a read is one page asked for once the channels are
    // known. The local network is not asked.
    auto wormnet = std::make_unique<FakeWormnet>();
    wormnet->channels = ":s 322 Worm #AnythingGoes 27 :00 Open games with any scheme\r\n";
    wormnet->game_lists["AnythingGoes"] = OPEN_GAMES;
    GameList list({.host = "127.0.0.1", .port = wormnet->port(), .name = "Skipper", .local_query = std::nullopt});
    REQUIRE(wh::test::until([&] {
        wormnet->update();
        list.update(0);
        // The chat server is left before the server goes.
        return list.status() == ListStatus::UP && !list.reading() && std::ranges::contains(wormnet->chat_lines, "QUIT");
    }));
    REQUIRE(list.games().size() == 2);

    // The read that starts by itself is refused. The server's address is
    // written out, so nothing is looked up, and where the system tells of
    // a refusal at once the read ends in the update it starts in; Windows
    // takes about two seconds to tell.
    wormnet.reset();
    REQUIRE(wh::test::until([&] {
        list.update(wh::protocol::wormnet::GAME_LIST_INTERVAL);
        return list.next_read() == 2 * wh::protocol::wormnet::GAME_LIST_INTERVAL;
    }));
    CHECK(list.status() == ListStatus::UNREACHABLE);
    CHECK(list.games().empty());
}

TEST_CASE("a list given no server asks none, and each of its reads ends in the frame it starts in", "[wormnet]") {
    // Left to itself, a list names no server, and no place on the local
    // network to ask.
    CHECK(GameListOptions{}.host.empty());
    CHECK_FALSE(GameListOptions{}.local_query.has_value());

    World world;
    GameListOptions options = world.options();
    options.host.clear();

    GameList list(options);
    CHECK(list.status() == ListStatus::CONNECTING);
    list.update(world.now);
    CHECK(list.status() == ListStatus::UNREACHABLE);
    CHECK_FALSE(list.reading());
    CHECK(list.read_at() == -1);
    CHECK(list.next_read() == wh::protocol::wormnet::GAME_LIST_INTERVAL);

    // The local network's games are listed as ever.
    REQUIRE(world.run(list, [&] { return !list.games().empty(); }));
    CHECK(list.games() == std::vector<ListedGame>{garden_game()});

    // The read a minute later, and one asked for, end as the first did.
    world.now = wh::protocol::wormnet::GAME_LIST_INTERVAL;
    list.update(world.now);
    CHECK_FALSE(list.reading());
    CHECK(list.next_read() == 2 * wh::protocol::wormnet::GAME_LIST_INTERVAL);
    list.refresh(world.now + 1);
    list.update(world.now + 1);
    CHECK_FALSE(list.reading());
    CHECK(list.status() == ListStatus::UNREACHABLE);
    CHECK(list.next_read() == (2 * wh::protocol::wormnet::GAME_LIST_INTERVAL) + 1);

    // The server at the list's port on this machine heard nothing.
    for (int frame = 0; frame < 10; ++frame) {
        world.wormnet.update();
        list.update(world.now + 1);
    }
    CHECK(world.wormnet.logins == 0);
    CHECK(world.wormnet.chat_connections == 0);
}

TEST_CASE("WormNET's part of the list tells of each read that ended, one that starts and ends within one update too",
          "[wormnet]") {
    // With no server to ask, a read fails as its request is first moved on.
    wh::protocol::wormnet::BrowseOptions options;
    options.host.clear();
    wh::wormnet::ServerGames games(std::move(options));
    CHECK_FALSE(games.take_read_ended());

    games.refresh(0);
    games.update(0);
    CHECK_FALSE(games.browser().busy());
    CHECK(games.take_read_ended());
    CHECK_FALSE(games.take_read_ended());

    // No read ran, and none ended.
    games.update(1);
    CHECK_FALSE(games.take_read_ended());

    // The read a minute later starts and fails inside this one update: no
    // update finds it running.
    games.update(wh::protocol::wormnet::GAME_LIST_INTERVAL);
    CHECK_FALSE(games.browser().busy());
    CHECK(games.take_read_ended());
    CHECK_FALSE(games.take_read_ended());
}

TEST_CASE("a local network full of games is read a part a frame", "[wormnet]") {
    World world;
    constexpr int GAMES = 70;
    constexpr std::size_t READ_A_FRAME = 64;
    world.host.games = GAMES;
    GameListOptions options = world.options();
    options.port = free_port();

    GameList list(options);
    // The first frame asks, the host answers with all its games at once, and
    // the frames after read them.
    list.update(world.now);
    REQUIRE(wh::test::until([&] {
        world.host.update();
        return world.host.queries == 1;
    }));
    REQUIRE(wh::test::until([&] {
        list.update(world.now);
        return !list.games().empty();
    }));
    CHECK(list.games().size() == READ_A_FRAME);
    REQUIRE(wh::test::until([&] {
        list.update(world.now);
        return list.games().size() == GAMES;
    }));
}

TEST_CASE("a connection that breaks gives its answer when the answer is whole, and none when it may be cut",
          "[wormnet]") {
    static constexpr std::string_view BODY = "<GAMELISTSTART>\r\n<GAMELISTEND>\r\n";

    struct Broken {
        std::string page;
        wh::wormnet::FetchState ends;
    };

    const Broken broken = GENERATE(
        Broken{.page = std::format("HTTP/1.1 200 OK\r\nContent-Length: {}\r\n\r\n{}", BODY.size(), BODY),
               .ends = wh::wormnet::FetchState::ANSWERED},
        Broken{.page = std::format("HTTP/1.1 200 OK\r\ncontent-length:{}\r\n\r\n{}", BODY.size(), BODY),
               .ends = wh::wormnet::FetchState::ANSWERED},
        // A byte short of what it says.
        Broken{.page = std::format("HTTP/1.1 200 OK\r\nContent-Length: {}\r\n\r\n{}", BODY.size() + 1, BODY),
               .ends = wh::wormnet::FetchState::FAILED},
        // Nothing says how long it is.
        Broken{.page = std::format("HTTP/1.1 200 OK\r\n\r\n{}", BODY), .ends = wh::wormnet::FetchState::FAILED},
        Broken{.page = std::format("HTTP/1.1 200 OK\r\nContent-Length: many\r\n\r\n{}", BODY),
               .ends = wh::wormnet::FetchState::FAILED},
        // Broken before its headers end.
        Broken{.page = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n", .ends = wh::wormnet::FetchState::FAILED});
    CAPTURE(broken.page);

    wh::wormnet::test::BreakingServer server(std::string(broken.page));
    wh::wormnet::HttpFetch fetch(
        {.host = "127.0.0.1", .port = server.port(), .request = "GET /wormageddonweb/GameList.asp HTTP/1.0\r\n\r\n"},
        0);
    wh::wormnet::FetchState state = wh::wormnet::FetchState::RUNNING;
    REQUIRE(wh::test::until([&] {
        server.update();
        state = fetch.update(0);
        return state != wh::wormnet::FetchState::RUNNING;
    }));
    CHECK(state == broken.ends);
    // It asked from this machine's address on the connection.
    CHECK(fetch.local_address() == "127.0.0.1");
}

TEST_CASE("a server that takes too long is given up, and read again when asked", "[wormnet]") {
    World world;
    world.host.answering = false;
    world.wormnet.silent = true;
    world.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;

    GameList list(world.options());
    REQUIRE(world.run(list, [&] { return world.wormnet.logins == 1; }));
    world.now = wh::wormnet::HTTP_TIME_LIMIT - 1;
    list.update(world.now);
    CHECK(list.status() == ListStatus::CONNECTING);
    world.now = wh::wormnet::HTTP_TIME_LIMIT;
    list.update(world.now);
    CHECK(list.status() == ListStatus::UNREACHABLE);
    CHECK_FALSE(list.reading());

    world.wormnet.silent = false;
    world.now += 500;
    list.refresh(world.now);
    CHECK(list.reading());
    REQUIRE(world.read(list));
    CHECK(list.status() == ListStatus::UP);
    CHECK(list.games() == std::vector<ListedGame>{password_game(), normal_game()});
    CHECK(world.wormnet.logins == 2);
}

TEST_CASE("the games are read again when asked, and the old ones stay while the read runs", "[wormnet]") {
    World world;
    world.host.answering = false;
    world.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    GameList list(world.options());
    REQUIRE(world.read(list));
    REQUIRE(list.games().size() == 2);

    world.wormnet.game_lists["AnythingGoes"] = wh::test::EMPTY_GAME_LIST;
    world.wormnet.game_lists["RopersHeaven"] = ROPE_GAMES;
    world.now = 5000;
    list.refresh(world.now);
    CHECK(list.reading());
    // Asked twice, it reads once.
    list.refresh(world.now);
    CHECK(list.games().size() == 2);

    REQUIRE(world.read(list));
    CHECK(list.games() == std::vector<ListedGame>{rope_game()});
    CHECK(list.read_at() == 5000);
    // The channels are not listed again so soon.
    CHECK(world.wormnet.chat_connections == 1);
    CHECK(world.wormnet.logins == 1);
}

TEST_CASE("the games are read again by themselves a minute after a read", "[wormnet]") {
    World world;
    world.host.answering = false;
    GameList list(world.options());
    REQUIRE(world.read(list));
    CHECK(list.games().empty());

    world.wormnet.game_lists["RopersHeaven"] = ROPE_GAMES;
    world.now = wh::protocol::wormnet::GAME_LIST_INTERVAL - 1;
    list.update(world.now);
    CHECK_FALSE(list.reading());
    world.now = wh::protocol::wormnet::GAME_LIST_INTERVAL;
    list.update(world.now);
    CHECK(list.reading());
    REQUIRE(world.read(list));
    CHECK(list.games() == std::vector<ListedGame>{rope_game()});
}

TEST_CASE("WormNET's games go when a read fails, and the local ones stay", "[wormnet]") {
    World world;
    world.wormnet.game_lists["AnythingGoes"] = OPEN_GAMES;
    GameList list(world.options());
    REQUIRE(world.run(list, [&] { return list.games().size() == 3; }));

    world.wormnet.game_lists["AnythingGoes"] = BROKEN_PAGE;
    world.wormnet.game_lists["RopersHeaven"] = BROKEN_PAGE;
    list.refresh(world.now);
    REQUIRE(world.read(list));
    CHECK(list.status() == ListStatus::UNREACHABLE);
    CHECK(list.games() == std::vector<ListedGame>{garden_game()});
}

TEST_CASE("a server that says no is told with its own words", "[wormnet]") {
    World world;
    world.host.answering = false;
    world.wormnet.login = "HTTP/1.1 200 OK\r\nFatalError: : Wr\xF3\xE6 jutro\r\n\r\n";

    GameList list(world.options());
    REQUIRE(world.read(list));
    CHECK(list.status() == ListStatus::REFUSED);
    CHECK(list.server_message() == "Wr\xC3\xB3\xC3\xA6 jutro");
    CHECK(list.games().empty());
}

TEST_CASE("an answer longer than any page is given up", "[wormnet]") {
    World world;
    world.host.answering = false;
    world.wormnet.login += std::string(wh::protocol::wormnet::http::MAX_RESPONSE_SIZE, ' ');

    GameList list(world.options());
    REQUIRE(world.read(list));
    CHECK(list.status() == ListStatus::UNREACHABLE);
}

TEST_CASE("a chat server that takes no nick, or refuses the address", "[wormnet]") {
    World world;
    world.host.answering = false;
    world.wormnet.chat = [](std::string_view line) {
        return std::string(line.starts_with("NICK") ? ":s 433 * Skipper :Nickname is already in use\r\n" : "");
    };

    GameList list(world.options());
    REQUIRE(world.read(list));
    CHECK(list.status() == ListStatus::NAME_REFUSED);
    CHECK(std::ranges::contains(world.wormnet.chat_lines,
                                std::format("NICK {}", wh::protocol::wormnet::irc::nick_attempt("Skipper", 9))));

    world.wormnet.chat = [](std::string_view line) {
        return std::string(line.starts_with("USER") ? ":s 465 * :You are banned\r\n" : "");
    };
    list.refresh(world.now);
    REQUIRE(world.read(list));
    CHECK(list.status() == ListStatus::BANNED);
}

TEST_CASE("a chat server that cannot be reached, hangs up or never answers", "[wormnet]") {
    World world;
    world.host.answering = false;
    const std::string working =
        std::exchange(world.wormnet.login, std::format("HTTP/1.1 200 OK\r\n\r\n<CONNECT 127.0.0.1:{}>", free_port()));

    GameList list(world.options());
    REQUIRE(world.read(list));
    CHECK(list.status() == ListStatus::UNREACHABLE);
    CHECK(world.wormnet.chat_connections == 0);

    world.wormnet.login = working;
    world.wormnet.chat_hangs_up = true;
    list.refresh(world.now);
    REQUIRE(world.read(list));
    CHECK(list.status() == ListStatus::UNREACHABLE);
    CHECK(world.wormnet.chat_connections == 1);

    // It takes the lines and says nothing: half a minute is its limit.
    world.wormnet.chat_hangs_up = false;
    world.wormnet.chat = [](std::string_view) { return std::string(); };
    world.wormnet.chat_lines.clear();
    list.refresh(world.now);
    REQUIRE(world.run(list, [&] {
        return std::ranges::any_of(world.wormnet.chat_lines,
                                   [](std::string_view line) { return line.starts_with("USER"); });
    }));
    CHECK(list.reading());
    world.now += wh::protocol::wormnet::IRC_TIME_LIMIT;
    list.update(world.now);
    CHECK_FALSE(list.reading());
    CHECK(list.status() == ListStatus::UNREACHABLE);
}
