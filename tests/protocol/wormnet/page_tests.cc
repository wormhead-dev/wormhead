// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::page: the tag scanner, <CONNECT> and the <GAME> rows,
// each rule with the case of the game's it follows.
#include <wh/protocol/wormnet/page.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace page = wh::protocol::wormnet::page;
using Tags = std::vector<std::string>;

namespace {

page::GameRow row(std::string name, std::string host, std::string address, std::int32_t flag, std::int32_t id,
                  std::int32_t type) {
    page::GameRow game;
    game.name = std::move(name);
    game.host = std::move(host);
    game.address = std::move(address);
    game.flag = flag;
    game.id = id;
    game.type = type;
    return game;
}

}  // namespace

TEST_CASE("the scanner's rules", "[wormnet-page]") {
    CHECK(page::tags("").empty());
    CHECK(page::tags("text <BR> more<CONNECT h>") == Tags{"BR", "CONNECT h"});
    // CR and LF vanish, also inside a tag.
    CHECK(page::tags("<a\r\nhref=\"x\">") == Tags{"ahref=\"x\""});
    // '<' starts again; '>' outside a tag is nothing.
    CHECK(page::tags("<a<b> c> <>") == Tags{"b", ""});
    // An unclosed tag at the end is not a tag.
    CHECK(page::tags("<BR><GAME x") == Tags{"BR"});
    // A NUL ends the body.
    CHECK(page::tags(std::string("<A>\0<B>", 7)) == Tags{"A"});
    // 999 bytes of a tag are kept.
    const std::string long_tag = "<" + std::string(1500, 'x') + ">";
    CHECK(page::tags(long_tag) == Tags{std::string(page::MAX_TAG_SIZE, 'x')});
}

TEST_CASE("CONNECT names the IRC server", "[wormnet-page]") {
    // Team17's login answer (2026-10-06).
    CHECK(page::find_irc_server("<CONNECT 54.220.28.168>\r\n<MOTD>") ==
          page::IrcServer{"54.220.28.168", 6667, "ELSILRACLIHP"});
    // wormnet.net's form, and MyWormNET's with a space before IRCPASS=.
    CHECK(page::find_irc_server("<CONNECT wormnet.netIRCPASS=WORMNETabc>") ==
          page::IrcServer{"wormnet.net", 6667, "WORMNETabc"});
    CHECK(page::find_irc_server("<connect h IRCPASS=pw>") == page::IrcServer{"h", 6667, "pw"});
    CHECK(page::find_irc_server("<CONNECT h:6668IRCPASS=x>") == page::IrcServer{"h", 6668, "x"});
    CHECK(page::find_irc_server("<CONNECT hIRCPASS=x:1>") == page::IrcServer{"h", 6667, "x:1"});
    CHECK(page::find_irc_server("<CONNECTh:7000>") == page::IrcServer{"h", 7000, "ELSILRACLIHP"});
    // The first CONNECT counts.
    CHECK(page::find_irc_server("<BR><CONNECT a><CONNECT b>").value().host == "a");
}

TEST_CASE("a CONNECT without a usable server is nothing", "[wormnet-page]") {
    CHECK_FALSE(page::find_irc_server("<MOTD>news</MOTD>"));
    CHECK_FALSE(page::find_irc_server("<CONNECT>"));
    CHECK_FALSE(page::find_irc_server("<CONNECT IRCPASS=x>"));
    CHECK_FALSE(page::find_irc_server("<CONNECT :6667>"));
    CHECK_FALSE(page::find_irc_server("<CONNECT h:>"));
    CHECK_FALSE(page::find_irc_server("<CONNECT h:x>"));
    CHECK_FALSE(page::find_irc_server("<CONNECT h:0>"));
    CHECK_FALSE(page::find_irc_server("<CONNECT h:65536>"));
    CHECK_FALSE(page::find_irc_server("<CONNECT h:99999999999>"));
    CHECK(page::find_irc_server("<CONNECT h:65535>").value().port == 65535);
}

TEST_CASE("a GAME row's numbers", "[wormnet-page]") {
    CHECK(page::parse_decimal("") == 0);
    CHECK(page::parse_decimal("-") == 0);
    CHECK(page::parse_decimal("0042") == 42);
    CHECK(page::parse_decimal("-17") == -17);
    CHECK(page::parse_decimal("2147483647") == 2147483647);
    CHECK(page::parse_decimal("-2147483648") == INT32_MIN);
    CHECK_FALSE(page::parse_decimal("2147483648"));
    CHECK_FALSE(page::parse_decimal("-2147483649"));
    // WA.exe's check misses these: they wrap.
    CHECK(page::parse_decimal("2147483650") == -2147483646);
    CHECK(page::parse_decimal("3000000000") == -1294967296);
    CHECK(page::parse_decimal("4294967300") == 4);
    CHECK(page::parse_decimal("-4294967300") == -4);
    // A digit after a wrapped value fails.
    CHECK_FALSE(page::parse_decimal("30000000000"));
    CHECK_FALSE(page::parse_decimal("99999999999"));
    CHECK_FALSE(page::parse_decimal("+1"));
    CHECK_FALSE(page::parse_decimal("1x"));
    CHECK_FALSE(page::parse_decimal(" 1"));
}

TEST_CASE("a GAME row's fields", "[wormnet-page]") {
    // An observed row, anonymized.
    const auto game = page::parse_game_row("Some\xA0Name SomeNick proxy.wormnet.net:9424 41 1 0 4341537 1686590802");
    REQUIRE(game);
    CHECK(game.value().name == "Some\xA0Name");
    CHECK(game.value().host == "SomeNick");
    CHECK(game.value().address == "proxy.wormnet.net:9424");
    CHECK(game.value().flag == 41);
    CHECK(game.value().joinable == 1);
    CHECK(game.value().password == 0);
    CHECK(game.value().id == 4341537);
    CHECK(game.value().type == 1686590802);
    CHECK(game.value().country() == "RU");
    CHECK(game.value().address_host() == "proxy.wormnet.net");
    CHECK(game.value().address_port() == 9424);

    // Runs of spaces are one, a tab is part of a field, fields after the type
    // are ignored, the host's client's escapes are characters again.
    const auto spaced = page::parse_game_row("  a\x11\x10\x15\tb  nick  1.2.3.4  49 0 1 -5 1686588496 extra");
    REQUIRE(spaced);
    CHECK(spaced.value().name == "a&\"\\\tb");
    CHECK(spaced.value().joinable == 0);
    CHECK(spaced.value().password == 1);
    CHECK(spaced.value().id == -5);
    CHECK(spaced.value().country() == "PL");
    CHECK(spaced.value().address_host() == "1.2.3.4");
    CHECK(spaced.value().address_port() == page::DEFAULT_GAME_PORT);
}

TEST_CASE("a GAME row that is nothing", "[wormnet-page]") {
    CHECK_FALSE(page::parse_game_row(""));
    CHECK_FALSE(page::parse_game_row("   "));
    CHECK_FALSE(page::parse_game_row("LISTSTART"));
    CHECK_FALSE(page::parse_game_row("a b c 1 1 0 0 5"));
    CHECK_FALSE(page::parse_game_row("a b c x 1 0 9 5"));
    CHECK_FALSE(page::parse_game_row("a b c 1 x 0 9 5"));
    CHECK_FALSE(page::parse_game_row("a b c 1 1 x 9 5"));
    CHECK_FALSE(page::parse_game_row("a b c 1 1 0 x 5"));
    CHECK_FALSE(page::parse_game_row("a b c 1 1 0"));
}

TEST_CASE("a GAME row's limits", "[wormnet-page]") {
    CHECK(page::parse_game_row("a b c 1 1 0 9").value().type == 0);
    CHECK(page::parse_game_row("a b c 1 1 0 9 x").value().type == 0);

    const std::string name(101, 'n');
    const std::string address(50, '1');
    const auto game = page::parse_game_row(name + " " + name + " " + address + " 1 1 0 9 0");
    REQUIRE(game);
    CHECK(game.value().name == std::string(100, 'n'));
    CHECK(game.value().host == std::string(100, 'n'));
    CHECK(game.value().address.empty());
    CHECK(page::parse_game_row("a b " + std::string(49, '1') + " 1 1 0 9 0").value().address.size() == 49);
}

TEST_CASE("a game's country", "[wormnet-page]") {
    page::GameRow game;
    CHECK_FALSE(game.country());
    game.type = static_cast<std::int32_t>(page::COUNTRY_TYPE_TAG);
    CHECK_FALSE(game.country());
    game.type = static_cast<std::int32_t>(page::COUNTRY_TYPE_TAG | 0x4C00U);
    CHECK_FALSE(game.country());
    game.type = static_cast<std::int32_t>(page::COUNTRY_TYPE_TAG | 0x0050U);
    CHECK_FALSE(game.country());
    game.type = static_cast<std::int32_t>(page::COUNTRY_TYPE_TAG | 0x4C50U);
    CHECK(game.country() == "PL");
}

TEST_CASE("a game's port is atol's, then a u16's", "[wormnet-page]") {
    page::GameRow game;
    const auto port_of = [&game](std::string address) {
        game.address = std::move(address);
        return game.address_port();
    };
    CHECK(port_of("h") == 17011);
    CHECK(port_of("h:9424") == 9424);
    CHECK(port_of("h: \t9424") == 9424);
    CHECK(port_of("h:+80") == 80);
    CHECK(port_of("h:-1") == 65535);
    CHECK(port_of("h:65536") == 17011);
    CHECK(port_of("h:70000") == 4464);
    CHECK(port_of("h:") == 17011);
    CHECK(port_of("h:   ") == 17011);
    CHECK(port_of("h:x") == 17011);
    CHECK(port_of("h:12x") == 12);
    // strtol clamps to a 32-bit long first.
    CHECK(port_of("h:99999999999") == 65535);
    CHECK(port_of("h:-99999999999") == 17011);
    CHECK(game.address_host() == "h");
}

TEST_CASE("a game list page", "[wormnet-page]") {
    // Team17's empty list (2026-10-06).
    CHECK(page::game_rows("<GAMELISTSTART>\r\n<GAMELISTEND>\r\n").empty());

    const std::string body =
        "<GAMELISTSTART>\r\n"
        "<GAME Rope\xA0race Skipper 1.2.3.4 37 1 0 11 1686588496><BR>\r\n"
        "<GAME Endgame Hooky 5.6.7.8:17012 49 1 1 12 1686588496><BR>\r\n"
        "<game Rope\xA0race\xA0"
        "again Skipper 1.2.3.4 37 1 0 11 0><BR>\r\n"
        "<GAME bad row><BR>\r\n"
        "<GAMES x y 1 1 0 13 0>\r\n"
        "<GAMELISTEND>\r\n";

    // A row whose name starts with "end" is kept; the second row of game 11
    // is not; <GAMES ...> is a GAME tag whose name starts with "S".
    auto endgame = row("Endgame", "Hooky", "5.6.7.8:17012", 49, 12, 1686588496);
    endgame.password = 1;
    CHECK(page::game_rows(body) ==
          std::vector<page::GameRow>{row("Rope\xA0race", "Skipper", "1.2.3.4", 37, 11, 1686588496), endgame,
                                     row("S", "x", "y", 1, 13, 0)});
}
