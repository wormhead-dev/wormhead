// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/join_game_page.hh>

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/protocol/wormnet/browse.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/wormnet/game_list.hh>
#include <wh/wormnet/listed_game.hh>
#include <wh/wormnet/server/listed_room.hh>

#include <support/fake_wormnet.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

using wh::app::host_asked;
using wh::app::join_asked;
using wh::app::join_game_rows;
using wh::app::join_game_status;
using wh::app::join_game_status_text;
using wh::app::join_game_values;
using wh::app::join_lit;
using wh::app::join_row;
using wh::app::join_row_id;
using wh::app::JoinGameRow;
using wh::app::JoinGameShown;
using wh::app::JoinGameStatus;
using wh::rmlui::PageFields;
using wh::rmlui::PageRows;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;
using wh::wormnet::GameList;
using wh::wormnet::GameListOptions;
using wh::wormnet::ListedGame;
using wh::wormnet::ListedRoom;
using wh::wormnet::ListStatus;

namespace {

// A game on the local network, then two of WormNET's, the second with a
// password and no country.
std::vector<ListedGame> three_games() {
    return {{.name = "Garden",
             .host = "Ola",
             .channel = "",
             .topic = "",
             .country = "",
             .password = true,
             .local_network = true,
             .address = "192.168.1.7",
             .port = 17011,
             .id = 0},
            {.name = "Normal game",
             .host = "Olek",
             .channel = "#AnythingGoes",
             .topic = "Open games",
             .country = "PL",
             .password = false,
             .local_network = false,
             .address = "10.0.0.7",
             .port = 17015,
             .id = 3407},
            {.name = "Rope race",
             .host = "Skipper",
             .channel = "#RopersHeaven",
             .topic = "",
             .country = "",
             .password = true,
             .local_network = false,
             .address = "1.2.3.4",
             .port = 17011,
             .id = 3401}};
}

// The rooms `games` (three_games()) are in: #AnythingGoes with its game,
// #Help with none, and #RopersHeaven with its game and no topic.
std::vector<ListedRoom> three_rooms(const std::vector<ListedGame>& games) {
    return {{.name = "#AnythingGoes", .topic = "Open games", .players = 27, .games = {games[1]}, .read = true},
            {.name = "#Help", .topic = "Ask here", .players = 1, .games = {}, .read = true},
            {.name = "#RopersHeaven", .topic = "", .players = 0, .games = {games[2]}, .read = true}};
}

JoinGameStatus up(std::optional<std::int64_t> read_ago_s = 12) {
    return {.status = ListStatus::UP,
            .reading = false,
            .server = "wormnet.example",
            .server_message = "",
            .nick = "Skipper",
            .read_ago_s = read_ago_s,
            .next_read_in_s = 48};
}

JoinGameStatus down(ListStatus status) {
    JoinGameStatus standing = up();
    standing.status = status;
    standing.read_ago_s = std::nullopt;
    return standing;
}

constexpr const char* NO_LOCAL_GAME = "No games on your local network right now.";

// Every field a row of the list has, as the page gives them.
PageFields head_row(const char* title, const char* topic, const char* players, bool local, const char* empty_note,
                    bool first = false) {
    return {{"head", true},
            {"title", std::string(title)},
            {"topic", std::string(topic)},
            {"players", std::string(players)},
            {"local", local},
            {"empty_note", std::string(empty_note)},
            {"name", std::string()},
            {"host", std::string()},
            {"country", std::string()},
            {"password", false},
            {"first", first},
            {"last", false}};
}

PageFields game_row_fields(const char* name, const char* host, const char* country, bool password, bool last = false) {
    return {{"head", false},
            {"title", std::string()},
            {"topic", std::string()},
            {"players", std::string()},
            {"local", false},
            {"empty_note", std::string()},
            {"name", std::string(name)},
            {"host", std::string(host)},
            {"country", std::string(country)},
            {"password", password},
            {"first", false},
            {"last", last}};
}

// The list three_games() and three_rooms() make, and its rows: the local
// network's head (0) and game (1), #AnythingGoes's head (2) and game (3),
// #Help's head (4), and #RopersHeaven's head (5) and game (6).
struct ThreeGames {
    std::vector<ListedGame> games = three_games();
    std::vector<ListedRoom> rooms = three_rooms(games);

    [[nodiscard]] JoinGameShown shown(std::optional<std::size_t> lit) const {
        return {.local = std::span(games).first(1), .rooms = rooms, .status = up(), .lit = lit};
    }
};

std::string text(const PageValues& values, const char* name) { return std::get<std::string>(values.at(name)); }

// A WormNET of the test's own on this machine for a list to read, and the
// list's clock. The local network is not asked.
struct Wormnet {
    wh::test::FakeWormnet server;
    std::int64_t now = 0;

    [[nodiscard]] GameListOptions options() const {
        return {.host = "127.0.0.1", .port = server.port(), .name = "Old Skipper", .local_query = std::nullopt};
    }

    // Frames of the list and the server until the read that runs has ended.
    [[nodiscard]] bool read(GameList& list) {
        return wh::test::until([&] {
            server.update();
            list.update(now);
            return list.status() != ListStatus::CONNECTING && !list.reading();
        });
    }
};

constexpr std::int64_t MINUTE = wh::protocol::wormnet::GAME_LIST_INTERVAL;

}  // namespace

TEST_CASE("the WormNET page waits for WormNET with the local network's head alone", "[app]") {
    PageFields local = head_row("Local network", "", "", true, NO_LOCAL_GAME, true);
    local["last"] = true;
    CHECK(join_game_values({}) ==
          PageValues{{"rows", PageRows{local}},
                     {"place_note", std::string()},
                     {"tray_note", std::string()},
                     {"dot", std::string("waiting")},
                     {"status", std::string("Connecting to WormNET…")},
                     {"read_note", std::string()},
                     {"read_hint", std::string("Read the list again")},
                     {"help", std::string("Up and down move through the rooms and their games.")},
                     {"join_up", std::string("#join-row-0")},
                     {"host_hint", false},
                     {"can_join", false},
                     {"join_action", std::string()},
                     {"lit", std::string()}});
}

TEST_CASE("the WormNET page lists the local network's games under their head, then each room under its own", "[app]") {
    const ThreeGames three;
    const PageValues values = join_game_values(three.shown(std::nullopt));
    CHECK(values.at("rows") ==
          PageValue{PageRows{head_row("Local network", "", "", true, "", true),
                             game_row_fields("Garden", "Hosted by Ola", "", true),
                             head_row("#AnythingGoes", "Open games", "27 players", false, ""),
                             game_row_fields("Normal game", "Hosted by Olek", "PL", false),
                             head_row("#Help", "Ask here", "1 player", false, "No games in this room right now."),
                             head_row("#RopersHeaven", "", "0 players", false, ""),
                             game_row_fields("Rope race", "Hosted by Skipper", "", true, true)}});
    CHECK(text(values, "tray_note").empty());

    // Each row is a head or a game, in the list's own order.
    const std::vector<JoinGameRow> rows = join_game_rows(std::span(three.games).first(1), three.rooms);
    REQUIRE(rows.size() == 7);
    CHECK((rows[0].room == nullptr && rows[0].game == nullptr));
    CHECK((rows[1].room == nullptr && rows[1].game == &three.games[0]));
    CHECK((rows[2].room == &three.rooms[0] && rows[2].game == nullptr));
    CHECK((rows[3].room == &three.rooms[0] && rows[3].game == &three.rooms[0].games[0]));
    CHECK((rows[4].room == &three.rooms[1] && rows[4].game == nullptr));
    CHECK((rows[5].room == &three.rooms[2] && rows[5].game == nullptr));
    CHECK((rows[6].room == &three.rooms[2] && rows[6].game == &three.rooms[2].games[0]));
}

TEST_CASE("the WormNET page's local network head says it has no game, and a room tells it wasn't read", "[app]") {
    ThreeGames three;
    three.rooms[1].read = false;
    const PageValues values =
        join_game_values({.local = {}, .rooms = three.rooms, .status = up(), .lit = std::nullopt});
    CHECK(values.at("rows") ==
          PageValue{PageRows{head_row("Local network", "", "", true, NO_LOCAL_GAME, true),
                             head_row("#AnythingGoes", "Open games", "27 players", false, ""),
                             game_row_fields("Normal game", "Hosted by Olek", "PL", false),
                             head_row("#Help", "Ask here", "1 player", false, "This room's games couldn't be read."),
                             head_row("#RopersHeaven", "", "0 players", false, ""),
                             game_row_fields("Rope race", "Hosted by Skipper", "", true, true)}});

    // Rooms with no game in any of them: each says so, the list says
    // nothing more, and the heads are rows all the same.
    const std::vector<ListedRoom> empty_rooms{{.name = "#Help", .topic = "", .players = 2, .games = {}, .read = true}};
    const PageValues empty = join_game_values({.local = {}, .rooms = empty_rooms, .status = up(), .lit = std::nullopt});
    PageFields help = head_row("#Help", "", "2 players", false, "No games in this room right now.");
    help["last"] = true;
    CHECK(empty.at("rows") == PageValue{PageRows{head_row("Local network", "", "", true, NO_LOCAL_GAME, true), help}});
    CHECK(text(empty, "tray_note").empty());
    CHECK(text(empty, "place_note").empty());
    CHECK(text(empty, "join_up") == "#join-row-1");
}

TEST_CASE("the WormNET page's head counts the games, or tells the lit one's place among them", "[app]") {
    const ThreeGames three;
    const auto place = [&three](std::optional<std::size_t> lit) {
        return text(join_game_values(three.shown(lit)), "place_note");
    };

    CHECK(place(std::nullopt) == "3 games");
    CHECK(place(std::size_t{1}) == "1 of 3");
    CHECK(place(std::size_t{3}) == "2 of 3");
    CHECK(place(std::size_t{6}) == "3 of 3");
    // A head is no game's place, and neither is a row that is no more.
    CHECK(place(std::size_t{0}) == "3 games");
    CHECK(place(std::size_t{4}) == "3 games");
    CHECK(place(std::size_t{7}) == "3 games");

    CHECK(text(join_game_values(
                   {.local = std::span(three.games).first(1), .rooms = {}, .status = up(), .lit = std::nullopt}),
               "place_note") == "1 game");
    CHECK(text(join_game_values({}), "place_note").empty());
}

TEST_CASE("up from the WormNET page's JOIN GAME is the lit row, or the last one", "[app]") {
    const ThreeGames three;
    const auto up_from = [&three](std::optional<std::size_t> lit) {
        return text(join_game_values(three.shown(lit)), "join_up");
    };

    CHECK(up_from(std::nullopt) == "#join-row-6");
    CHECK(up_from(std::size_t{0}) == "#join-row-0");
    CHECK(up_from(std::size_t{3}) == "#join-row-3");
    CHECK(up_from(std::size_t{4}) == "#join-row-4");
    CHECK(up_from(std::size_t{6}) == "#join-row-6");
    CHECK(up_from(std::size_t{9}) == "#join-row-6");
}

TEST_CASE("the WormNET page's footer tells of the lit row's room, or that it is on the local network", "[app]") {
    const ThreeGames three;
    const auto help = [&three](std::optional<std::size_t> lit) {
        return text(join_game_values(three.shown(lit)), "help");
    };

    CHECK(help(std::nullopt) == "Up and down move through the rooms and their games.");
    CHECK(help(std::size_t{0}) == "Games on your local network.");
    CHECK(help(std::size_t{1}) == "Garden is a game on your local network.");
    // A room's head and its games alike.
    CHECK(help(std::size_t{2}) == "#AnythingGoes: Open games");
    CHECK(help(std::size_t{3}) == "#AnythingGoes: Open games");
    CHECK(help(std::size_t{4}) == "#Help: Ask here");
    // A room with no topic is its name alone.
    CHECK(help(std::size_t{5}) == "#RopersHeaven");
    CHECK(help(std::size_t{6}) == "#RopersHeaven");
    CHECK(help(std::size_t{7}) == "Up and down move through the rooms and their games.");
}

TEST_CASE("JOIN GAME joins the lit game, on the local network or on WormNET, with a password too", "[app]") {
    const ThreeGames three;
    const auto values = [&three](std::optional<std::size_t> lit) { return join_game_values(three.shown(lit)); };
    const auto flag = [](const PageValues& shown, const char* name) { return std::get<bool>(shown.at(name)); };

    // The local network's game and the rooms' games, on WormNET, the first
    // and last asking for a password: their rows' keys.
    for (const std::size_t game : {std::size_t{1}, std::size_t{3}, std::size_t{6}}) {
        CAPTURE(game);
        const PageValues shown = values(game);
        CHECK(flag(shown, "can_join"));
        CHECK(text(shown, "join_action") == std::format("join:game:{}", game));
    }

    // A head, a row that is no more, or none lit: nothing to join.
    for (const std::optional<std::size_t> none :
         {std::optional<std::size_t>{0U}, std::optional<std::size_t>{7U}, std::optional<std::size_t>{}}) {
        const PageValues shown = values(none);
        CHECK_FALSE(flag(shown, "can_join"));
        CHECK(text(shown, "join_action").empty());
    }
}

TEST_CASE("the WormNET page's footer offers to host a game while a head is lit", "[app]") {
    const ThreeGames three;
    const auto hosts = [&three](std::optional<std::size_t> lit) {
        return join_game_values(three.shown(lit)).at("host_hint") == PageValue{true};
    };

    // The local network's head and the rooms'; not a game's row, or a row
    // that is no more.
    CHECK(hosts(std::size_t{0}));
    CHECK(hosts(std::size_t{2}));
    CHECK(hosts(std::size_t{4}));
    CHECK(hosts(std::size_t{5}));
    CHECK_FALSE(hosts(std::nullopt));
    CHECK_FALSE(hosts(std::size_t{1}));
    CHECK_FALSE(hosts(std::size_t{3}));
    CHECK_FALSE(hosts(std::size_t{6}));
    CHECK_FALSE(hosts(std::size_t{7}));
}

TEST_CASE("the WormNET page's status line names the server, and says when its games were read", "[app]") {
    const ThreeGames three;
    PageValues values = join_game_values(three.shown(std::nullopt));
    CHECK(text(values, "dot") == "up");
    CHECK(text(values, "status") == "wormnet.example");
    CHECK(text(values, "read_note") == "Read 12 s ago");
    CHECK(text(values, "read_hint") == "Read the list again");

    // While a read runs the games read before stay, and the line says so.
    JoinGameStatus reading = up();
    reading.reading = true;
    JoinGameShown shown = three.shown(std::nullopt);
    shown.status = reading;
    values = join_game_values(shown);
    CHECK(text(values, "read_note") == "Reading…");

    shown.status = up(std::nullopt);
    CHECK(text(join_game_values(shown), "read_note") == "Reading…");

    // A server with no room leaves the local network's head to say there is
    // no game, and the list says nothing more.
    values = join_game_values({.local = {}, .rooms = {}, .status = up(), .lit = std::nullopt});
    CHECK(text(values, "tray_note").empty());
}

TEST_CASE("the WormNET page says why WormNET gives no games, and when it is asked again", "[app]") {
    constexpr const char* LOCAL_STILL =
        "Games on your local network still show up here. Games from WormNET appear as soon as the server answers.";
    const std::vector<ListedGame> games = three_games();

    PageValues values = join_game_values({.local = std::span(games).first(1),
                                          .rooms = {},
                                          .status = down(ListStatus::UNREACHABLE),
                                          .lit = std::nullopt});
    CHECK(text(values, "dot") == "down");
    CHECK(text(values, "status") == "Can't reach WormNET.");
    CHECK(text(values, "read_note") == "Trying again in 48 s");
    CHECK(text(values, "read_hint") == "Try again now");
    CHECK(text(values, "tray_note") == LOCAL_STILL);
    // The local network's games are listed all the same.
    CHECK(std::get<PageRows>(values.at("rows")).size() == 2);

    JoinGameStatus trying = down(ListStatus::UNREACHABLE);
    trying.reading = true;
    CHECK(text(join_game_values({.local = {}, .rooms = {}, .status = trying, .lit = std::nullopt}), "read_note") ==
          "Trying again…");

    // The server's own words, when it sent some.
    JoinGameStatus refused = down(ListStatus::REFUSED);
    CHECK(text(join_game_values({.local = {}, .rooms = {}, .status = refused, .lit = std::nullopt}), "status") ==
          "WormNET refused this connection.");
    refused.server_message = "Closed for the night";
    values = join_game_values({.local = {}, .rooms = {}, .status = refused, .lit = std::nullopt});
    CHECK(text(values, "status") == "Closed for the night");
    CHECK(text(values, "dot") == "down");
    CHECK(text(values, "tray_note") == LOCAL_STILL);

    CHECK(text(join_game_values(
                   {.local = {}, .rooms = {}, .status = down(ListStatus::NAME_REFUSED), .lit = std::nullopt}),
               "status") == "WormNET didn't accept the name Skipper.");
    CHECK(text(join_game_values({.local = {}, .rooms = {}, .status = down(ListStatus::BANNED), .lit = std::nullopt}),
               "status") == "WormNET refused this connection.");
}

TEST_CASE("a WormNET page row's id and its lit text name the row", "[app]") {
    CHECK(join_row_id(0) == "join-row-0");
    CHECK(join_row_id(27) == "join-row-27");

    CHECK(join_row("join-row-0") == 0);
    CHECK(join_row("join-row-27") == 27);
    CHECK_FALSE(join_row("join-row-").has_value());
    CHECK_FALSE(join_row("join-row-x").has_value());
    CHECK_FALSE(join_row("tab-game").has_value());
    CHECK_FALSE(join_row("join-game").has_value());
    CHECK_FALSE(join_row("").has_value());

    CHECK(host_asked("join:host:0") == 0);
    CHECK(host_asked("join:host:12") == 12);
    CHECK_FALSE(host_asked("join:host:").has_value());
    CHECK_FALSE(host_asked("join:host:x").has_value());
    CHECK_FALSE(host_asked("join:host").has_value());
    CHECK_FALSE(host_asked("join:read").has_value());
    CHECK_FALSE(host_asked("join-row-0").has_value());

    CHECK(join_asked("join:game:3") == 3);
    CHECK(join_asked("join:game:12") == 12);
    CHECK_FALSE(join_asked("join:game:").has_value());
    CHECK_FALSE(join_asked("join:game:x").has_value());
    CHECK_FALSE(join_asked("join:host:3").has_value());
    CHECK_FALSE(join_asked("join:read").has_value());

    CHECK(join_lit("0") == 0);
    CHECK(join_lit("12") == 12);
    CHECK_FALSE(join_lit("").has_value());
    CHECK_FALSE(join_lit("1x").has_value());
    CHECK_FALSE(join_lit("-1").has_value());
    CHECK_FALSE(join_lit("99999999999999999999999").has_value());
}

TEST_CASE(
    "the WormNET page's status is the list's: the server by its name, when its games were read and when they "
    "are read next",
    "[app]") {
    Wormnet wormnet;
    const GameListOptions options = wormnet.options();
    GameList list(options);

    // Before the first read ends nothing was read, and the nick is the one
    // made from the name.
    JoinGameStatus status = join_game_status(list, options, 0);
    CHECK(status.status == ListStatus::CONNECTING);
    CHECK_FALSE(status.read_ago_s.has_value());
    CHECK(status.server == "127.0.0.1");
    CHECK(status.nick == "OldSkipper");

    // Read at one second: twelve and a half seconds later that is 12 s ago,
    // and the 47.5 s to the next read are 48.
    constexpr std::int64_t READ_AT = 1000;
    constexpr std::int64_t LATER = 13'500;
    wormnet.now = READ_AT;
    REQUIRE(wormnet.read(list));
    CHECK(join_game_status(list, options, LATER) == JoinGameStatus{.status = ListStatus::UP,
                                                                   .reading = false,
                                                                   .server = "127.0.0.1",
                                                                   .server_message = "",
                                                                   .nick = "OldSkipper",
                                                                   .read_ago_s = 12,
                                                                   .next_read_in_s = 48});
    // A second begun counts until the read starts, and no time is left after.
    CHECK(join_game_status(list, options, READ_AT + MINUTE - 1).next_read_in_s == 1);
    CHECK(join_game_status(list, options, READ_AT + MINUTE).next_read_in_s == 0);
    CHECK(join_game_status(list, options, READ_AT + MINUTE + 1).next_read_in_s == 0);

    // A read asked for runs, with the server still up.
    list.refresh(LATER);
    status = join_game_status(list, options, LATER);
    CHECK(status.status == ListStatus::UP);
    CHECK(status.reading);
    CHECK(status.read_ago_s == 12);
    wormnet.now = LATER;
    REQUIRE(wormnet.read(list));
    status = join_game_status(list, options, LATER);
    CHECK_FALSE(status.reading);
    CHECK(status.read_ago_s == 0);
    CHECK(status.next_read_in_s == 60);
}

TEST_CASE("the WormNET page's status tells a server that can't be reached, and one that refuses with its words",
          "[app]") {
    Wormnet wormnet;
    GameListOptions options = wormnet.options();

    SECTION("a port nobody listens on") {
        {
            const auto listener = wh::network::TcpListener::open({.address = wh::network::LOOPBACK});
            REQUIRE(listener.has_value());
            options.port = listener.value().local_endpoint().value().port;
        }

        GameList list(options);
        REQUIRE(wormnet.read(list));
        constexpr std::int64_t HALF_A_SECOND = 500;
        const JoinGameStatus status = join_game_status(list, options, HALF_A_SECOND);
        CHECK(status.status == ListStatus::UNREACHABLE);
        CHECK_FALSE(status.reading);
        CHECK_FALSE(status.read_ago_s.has_value());
        // 59.5 s are 60.
        CHECK(status.next_read_in_s == 60);
        CHECK(join_game_status_text(status) == "Can't reach WormNET.");

        // Tried again, it is a read that runs.
        list.refresh(HALF_A_SECOND);
        CHECK(join_game_status(list, options, HALF_A_SECOND).reading);
    }

    SECTION("a server that says no") {
        wormnet.server.login = "HTTP/1.1 200 OK\r\nFatalError: : Closed for the night\r\n\r\n";
        GameList list(options);
        REQUIRE(wormnet.read(list));
        const JoinGameStatus status = join_game_status(list, options, 0);
        CHECK(status.status == ListStatus::REFUSED);
        CHECK(status.server_message == "Closed for the night");
        CHECK(join_game_status_text(status) == "Closed for the night");
    }
}
