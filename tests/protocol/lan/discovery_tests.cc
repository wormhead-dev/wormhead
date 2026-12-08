// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lan: the LAN list's query, and a host's answer as WA.exe 3.8.1
// sent it (a game hosted on a local network).
#include <wh/protocol/lan/discovery.hh>

#include <support/bytes_text.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

namespace lan = wh::protocol::lan;
using wh::protocol::test::Bytes;
using wh::protocol::test::hex;

namespace {

// The answer of a WA.exe 3.8.1 host to the query: game "WORMHEAD", host
// "lolxd", no password, open, port 17011.
Bytes recorded_answer() {
    Bytes bytes(lan::GAME_SIZE);
    const Bytes head = hex("00 00 00 00 d0 07 00 00 57 4f 52 4d 48 45 41 44");
    const Bytes nick = hex("6c 6f 6c 78 64");
    const Bytes tail =
        hex("00 01 73 42 00 00 21 c2 40 25 a8 6d d2 11 bb 5e 00 a0 c9 44 6d 67 22 c2 40 25 a8 6d d2 11 bb 5e 00 a0 c9 "
            "44 6d "
            "67");
    std::ranges::copy(head, bytes.begin());
    std::ranges::copy(nick, bytes.begin() + 88);
    std::ranges::copy(tail, bytes.begin() + 118);
    return bytes;
}

}  // namespace

TEST_CASE("the LAN list's query", "[lan]") {
    const auto query = lan::query();
    CHECK(Bytes(query.begin(), query.end()) == hex("08 00 00 00 d1 07 00 00"));
}

TEST_CASE("a 3.8.1 host's answer", "[lan]") {
    const Bytes answer = recorded_answer();
    CHECK(lan::read_game(answer).value() ==
          lan::Game{.name = "WORMHEAD", .host = "lolxd", .password = false, .joinable = true, .port = 17011});
    CHECK(lan::game_answer(lan::read_game(answer).value()) == answer);

    // A datagram longer than a record is read the same.
    Bytes longer = answer;
    longer.push_back(0xFF);
    CHECK(lan::read_game(longer).value().name == "WORMHEAD");
}

TEST_CASE("a game's flags and port", "[lan]") {
    const lan::Game game{.name = "Rope race", .host = "Skipper", .password = true, .joinable = false, .port = 17020};
    CHECK(lan::read_game(lan::game_answer(game)).value() == game);

    // Joinable is the byte 1 alone.
    Bytes other = lan::game_answer({.name = "a", .host = "b", .password = false, .joinable = true, .port = 1});
    other[119] = 2;
    CHECK_FALSE(lan::read_game(other).value().joinable);
}

TEST_CASE("names cut to their fields", "[lan]") {
    const std::string long_name(40, 'n');
    const auto game =
        lan::read_game(
            lan::game_answer({.name = long_name, .host = long_name, .password = false, .joinable = true, .port = 1}))
            .value();
    CHECK(game.name == std::string(lan::GAME_NAME_SIZE - 1, 'n'));
    CHECK(game.host == std::string(lan::HOST_NAME_SIZE - 1, 'n'));
}

TEST_CASE("what is not a game's answer", "[lan]") {
    const Bytes answer = recorded_answer();
    CHECK(lan::read_game(Bytes(answer.begin(), answer.end() - 1)).error() == lan::GameError::TOO_SHORT);

    Bytes query = answer;
    query[4] = 0xD1;
    CHECK(lan::read_game(query).error() == lan::GameError::NOT_A_GAME);

    Bytes other = answer;
    other[140] = 0x23;
    CHECK(lan::read_game(other).error() == lan::GameError::OTHER_GAME);

    Bytes unended_name = answer;
    std::ranges::fill_n(unended_name.begin() + 8, lan::GAME_NAME_SIZE, std::uint8_t{'a'});
    CHECK(lan::read_game(unended_name).error() == lan::GameError::BAD_TEXT);

    Bytes unended_host = answer;
    std::ranges::fill_n(unended_host.begin() + 88, lan::HOST_NAME_SIZE, std::uint8_t{'a'});
    CHECK(lan::read_game(unended_host).error() == lan::GameError::BAD_TEXT);
}

TEST_CASE("a host's discovery socket answers queries", "[lan]") {
    lan::HostDiscovery discovery;
    const auto query = lan::query();
    CHECK(discovery.asks_for_record(query));

    // Another opcode, a game's record, a datagram too long.
    CHECK_FALSE(discovery.asks_for_record(lan::game_answer({})));
    CHECK(discovery.asks_for_record(query));
    std::vector<std::uint8_t> long_query(query.begin(), query.end());
    long_query.resize(lan::HOST_BUFFER_SIZE + 1);
    CHECK_FALSE(discovery.asks_for_record(long_query));
    long_query.resize(lan::HOST_BUFFER_SIZE);
    CHECK(discovery.asks_for_record(long_query));

    // A short datagram reads the opcode the last one left.
    const std::array<std::uint8_t, 2> short_datagram{1, 2};
    CHECK(discovery.asks_for_record(short_datagram));
    CHECK_FALSE(discovery.asks_for_record(lan::game_answer({})));
    CHECK_FALSE(discovery.asks_for_record(short_datagram));
    CHECK_FALSE(lan::HostDiscovery().asks_for_record(short_datagram));
}

TEST_CASE("a LAN game's name when the host gives none", "[lan]") {
    CHECK(lan::default_game_name("Worm", 9, 5) == "Worm 09:05");
    CHECK(lan::default_game_name("A nick of sixteen", 23, 59) == "A nick of sixteen 23");
}

TEST_CASE("a host's record cuts its texts to their fields", "[lan]") {
    const auto record = lan::game_answer(
        {.name = std::string(40, 'n'), .host = std::string(40, 'h'), .password = true, .joinable = true, .port = 1});
    const auto game = lan::read_game(record).value();
    CHECK(game.name == std::string(29, 'n'));
    CHECK(game.host == std::string(29, 'h'));
}
