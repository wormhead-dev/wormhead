// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::http: the request bytes WA.exe sends and the answers the
// browse list reads.
#include <wh/protocol/wormnet/http.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace http = wh::protocol::wormnet::http;

namespace {

std::vector<std::uint8_t> bytes(std::string_view text) {
    std::vector<std::uint8_t> data(text.size());
    std::ranges::transform(text, data.begin(), [](char letter) { return std::bit_cast<std::uint8_t>(letter); });
    return data;
}

http::Response parse(std::string_view text) { return http::parse_response(bytes(text)); }

}  // namespace

TEST_CASE("the request is WA.exe's bytes", "[wormnet-http]") {
    // A capture of WA.exe's request that Team17's server answered.
    CHECK(http::request_text("wormnet1.team17.com", 80, http::game_list_path("#AnythingGoes"), http::Edition::STEAM,
                             {}) ==
          "GET Http://wormnet1.team17.com:80/wormageddonweb/GameList.asp?Channel=AnythingGoes HTTP/1.0\r\n"
          "User-Agent: T17Client/3.8.1 (Steam)\r\n"
          "Pragma: No-Cache\r\n"
          "\r\n");
    CHECK(http::request_text("h", 8080, http::login_path(), http::Edition::CD, {}) ==
          "GET Http://h:8080/wormageddonweb/Login.asp?UserName=&Password=&IPAddress= HTTP/1.0\r\n"
          "User-Agent: T17Client/3.8.1 (CD)\r\n"
          "Pragma: No-Cache\r\n"
          "\r\n");

    const std::vector<http::Cookie> cookies{{"snooper", "true"}, {"User", "abc"}};
    CHECK(http::request_text("h", 80, "x", http::Edition::NONE, cookies) ==
          "GET Http://h:80/wormageddonweb/x HTTP/1.0\r\n"
          "User-Agent: T17Client/3.8.1\r\n"
          "Pragma: No-Cache\r\n"
          "Cookie: snooper=true; User=abc\r\n"
          "\r\n");

    const http::SessionHeaders session{.user_level = "0", .user_server_ident = "2"};
    CHECK(http::request_text("h", 80, "x", http::Edition::STEAM, cookies, session) ==
          "GET Http://h:80/wormageddonweb/x HTTP/1.0\r\n"
          "User-Agent: T17Client/3.8.1 (Steam)\r\n"
          "Pragma: No-Cache\r\n"
          "Cookie: snooper=true; User=abc\r\n"
          "UserLevel: 0\r\n"
          "UserServerIdent: 2\r\n"
          "\r\n");

    // Control bytes are stripped and values of ID_CAPACITY or more are dropped.
    const http::SessionHeaders dirty{.user_level = "1\r\nInjected: yes", .user_server_ident = std::string(40, '9')};
    CHECK(http::request_text("h", 80, "x", http::Edition::STEAM, {}, dirty) ==
          "GET Http://h:80/wormageddonweb/x HTTP/1.0\r\n"
          "User-Agent: T17Client/3.8.1 (Steam)\r\n"
          "Pragma: No-Cache\r\n"
          "UserLevel: 1Injected: yes\r\n"
          "\r\n");
}

TEST_CASE("the edition suffixes", "[wormnet-http]") {
    CHECK(http::edition_suffix(http::Edition::CD) == " (CD)");
    CHECK(http::edition_suffix(http::Edition::STEAM) == " (Steam)");
    CHECK(http::edition_suffix(http::Edition::NONE).empty());
}

TEST_CASE("a game list path and channel scheme path drop one '#'", "[wormnet-http]") {
    CHECK(http::game_list_path("#Help") == "GameList.asp?Channel=Help");
    CHECK(http::game_list_path("Help") == "GameList.asp?Channel=Help");
    CHECK(http::game_list_path("##x") == "GameList.asp?Channel=#x");

    CHECK(http::request_channel_scheme_path("#AnythingGoes") == "RequestChannelScheme.asp?Channel=AnythingGoes");
    CHECK(http::request_channel_scheme_path("AnythingGoes") == "RequestChannelScheme.asp?Channel=AnythingGoes");
    CHECK(http::request_channel_scheme_path("##x") == "RequestChannelScheme.asp?Channel=#x");
}

TEST_CASE("an answer's status, cookies, error and body", "[wormnet-http]") {
    const http::Response login = parse(
        "HTTP/1.1 200 OK\r\n"
        "Server: Apache/2.4.25 (Debian)\r\n"
        "SetUserId: : 2\r\n"
        "Set-Cookie: snooper=true\r\n"
        "set-cookie:User=abc; path=/\r\n"
        "Set-Cookie: broken\r\n"
        "\r\n"
        "<CONNECT 54.220.28.168>\r\n<MOTD>");
    CHECK(login.status == 200);
    CHECK(login.ok());
    CHECK(login.cookies == std::vector<http::Cookie>{{"snooper", "true"}, {"User", "abc"}});
    CHECK_FALSE(login.error);
    CHECK(login.body == "<CONNECT 54.220.28.168>\r\n<MOTD>");

    // LF alone ends lines too; the value after "Name: : ".
    const http::Response refused = parse("HTTP/1.0 403 Forbidden\nFatalError: : Banned\n\nbody");
    CHECK(refused.status == 403);
    CHECK_FALSE(refused.ok());
    CHECK(refused.error == "Banned");
    CHECK(refused.body == "body");

    CHECK(parse("HTTP/1.0 200\r\nRetryError: later\r\n\r\n").error == "later");
    CHECK(parse("HTTP/1.0 200\r\nerror:  :  text\r\n\r\n").error == "text");
    CHECK(parse("HTTP/1.0 200\r\nError:\r\n\r\n").error == "");
}

TEST_CASE("statuses WA.exe would not read are 1000", "[wormnet-http]") {
    CHECK(parse("").status == 1000);
    CHECK(parse("\r\nbody").status == 1000);
    CHECK(parse("\r\nbody").body == "body");
    CHECK(parse("ICY 200 OK\r\n\r\n").status == 1000);
    CHECK(parse("HTTP/1.0\r\n\r\n").status == 1000);
    CHECK(parse("HTTP/1.0 \r\n\r\n").status == 1000);
    CHECK(parse("HTTP/1.0 OK\r\n\r\n").status == 1000);
    CHECK(parse("http/1.0  204\r\n\r\n").status == 204);
    CHECK(parse("HTTP/1.0 2").status == 2);
    CHECK(parse("HTTP/1.0 2000 x").status == 200);
    CHECK(parse("HTTP/1.0 20x").status == 20);
    CHECK_FALSE(parse("HTTP/1.0 199\r\n\r\n").ok());
    CHECK_FALSE(parse("HTTP/1.0 300\r\n\r\n").ok());
}

TEST_CASE("an answer without a blank line has no body", "[wormnet-http]") {
    const http::Response answer = parse("HTTP/1.0 200 OK\r\nSet-Cookie: a=b");
    CHECK(answer.status == 200);
    CHECK(answer.cookies == std::vector<http::Cookie>{{"a", "b"}});
    CHECK(answer.body.empty());
}

TEST_CASE("a cookie of a stored name replaces it", "[wormnet-http]") {
    std::vector<http::Cookie> jar;
    http::store_cookie(jar, {"a", "1"});
    http::store_cookie(jar, {"b", "2"});
    http::store_cookie(jar, {"a", "3"});
    CHECK(jar == std::vector<http::Cookie>{{"a", "3"}, {"b", "2"}});
}

TEST_CASE("a game's name as Game.asp takes it", "[wormnet-http]") {
    CHECK(http::encode_game_name("My Game") == "My\xA0Game");
    CHECK(http::encode_game_name("Ola's game") == "Ola%12s\xA0game");
    CHECK(http::encode_game_name(" a  b ") ==
          "\xA0"
          "a\xA0\xA0"
          "b\xA0");
    CHECK(http::encode_game_name("").empty());
    // The six bytes that stand for others, and the four escaped as themselves.
    CHECK(http::encode_game_name("\"&'<>\\") == "%10%11%12%13%14%15");
    CHECK(http::encode_game_name("#+\t\x01") == "%23%2B%09%01");
    // Every other printable byte, and every byte from 0x7F, raw.
    CHECK(http::encode_game_name("?=/:;@[]^`{|}~!$()*,-.") == "?=/:;@[]^`{|}~!$()*,-.");
    CHECK(http::encode_game_name("\x7F\x80\xA0\xFF") == "\x7F\x80\xA0\xFF");
    // A '%' is escaped only before two hex digits, which stay.
    CHECK(http::encode_game_name("%41") == "%2541");
    CHECK(http::encode_game_name("%aF%") == "%25aF%");
    CHECK(http::encode_game_name("%4") == "%4");
    CHECK(http::encode_game_name("%4g") == "%4g");
    CHECK(http::encode_game_name("% 1") ==
          "%\xA0"
          "1");
    CHECK(http::encode_game_name("%1 ") == "%1\xA0");
    // A byte from 0x80 is no hex digit.
    const std::string high{'%', '\xB1', '1'};
    CHECK(http::encode_game_name(high) == high);
    // The name ends at its first NUL.
    CHECK(http::encode_game_name(std::string_view("a b\0c", 5)) ==
          "a\xA0"
          "b");
}

TEST_CASE("every byte through the game-name encoder", "[wormnet-http]") {
    for (int value = 1; value <= 0xFF; ++value) {
        const auto byte = static_cast<char>(value);
        const std::string encoded = http::encode_game_name(std::string(1, byte));
        const bool escaped = value < 0x20 || byte == '"' || byte == '#' || byte == '&' || byte == '\'' || byte == '+' ||
                             byte == '<' || byte == '>' || byte == '\\';
        CAPTURE(value);
        CHECK(encoded.size() == (escaped ? 3U : 1U));

        if (!escaped) {
            CHECK(encoded[0] == (value == 0x20 ? static_cast<char>(0xA0) : byte));
        }
    }
}

TEST_CASE("Game.asp's Create", "[wormnet-http]") {
    // The example request of the WormNET HTTP interface.
    http::CreateGame game{.name = "My Game",
                          .address = "192.168.1.10",
                          .port = http::DEFAULT_GAME_PORT,
                          .nick = "Wormy",
                          .password = false,
                          .channel = "#AnythingGoes",
                          .loc = 48,
                          .country = 0x4C50};
    CHECK(
        http::create_game_path(game) ==
        "Game.asp?Cmd=Create&Name=My\xA0Game&HostIP=192.168.1.10&Nick=Wormy&Chan=AnythingGoes&Loc=48&Type=1686588496");

    game.port = 17012;
    game.password = true;
    game.channel = "##x";
    game.loc = -1;
    game.country = 0;
    CHECK(http::create_game_path(game) ==
          "Game.asp?Cmd=Create&Name=My\xA0Game&HostIP=192.168.1.10:17012&Nick=Wormy&Pwd=1&Chan=#x&Loc=-1&Type="
          "1686568960");

    game.port = -1;
    game.channel = "Help";
    CHECK(http::create_game_path(game).contains("&HostIP=192.168.1.10:-1&"));
    CHECK(http::create_game_path(game).contains("&Chan=Help&"));
}

TEST_CASE("Game.asp's Close and Failed", "[wormnet-http]") {
    CHECK(http::close_game_path({.game_id = "1234", .name = "a&b", .host_id = "", .guest_id = "", .game_type = "0"}) ==
          "Game.asp?Cmd=Close&GameID=1234&Name=a%11b&HostID=&GuestID=&GameType=0");
    CHECK(http::close_game_path(
              {.game_id = "1234", .name = "Ola's game", .host_id = "", .guest_id = "", .game_type = "0"}) ==
          "Game.asp?Cmd=Close&GameID=1234&Name=Ola%12s\xA0game&HostID=&GuestID=&GameType=0");
    CHECK(http::close_game_path({.game_id = "", .name = "", .host_id = "7", .guest_id = "9", .game_type = "2"}) ==
          "Game.asp?Cmd=Close&GameID=&Name=&HostID=7&GuestID=9&GameType=2");
    CHECK(http::failed_game_path("1234", "2") == "Game.asp?Cmd=Failed&GameID=1234&UserID=2");
    CHECK(http::failed_game_path("", "") == "Game.asp?Cmd=Failed&GameID=&UserID=");
}

TEST_CASE("Create's numbers and the address it refuses", "[wormnet-http]") {
    CHECK(http::game_type_value(0) == 1686568960);
    CHECK(http::game_type_value(0xFFFF) == 1686634495);

    CHECK(http::country_word("PL") == 0x4C50);
    CHECK(http::country_word("pl") == 0x4C50);
    CHECK(http::country_word("Gb") == 0x4247);
    CHECK(http::country_word("") == 0);
    CHECK(http::country_word("P") == 0);
    CHECK(http::country_word("POL") == 0);
    CHECK(http::country_word("@A") == 0);
    CHECK(http::country_word("[A") == 0);
    CHECK(http::country_word("{A") == 0);
    CHECK(http::country_word("A1") == 0);
    CHECK(http::country_word("\xE0"
                             "A") == 0);
    CHECK(http::country_word("A\xFF") == 0);
    CHECK(http::country_word(std::string_view("A\0", 2)) == 0);

    // Every classic WormNET flag (0-48), plus "UK" as an alias for "GB" (0).
    constexpr std::array<std::string_view, 49> CLASSIC_FLAGS{
        "GB", "AR", "AU", "AT", "BE", "BR", "CA", "HR", "BA", "CY", "CZ", "DK", "FI", "FR", "GE", "DE", "GR",
        "HK", "HU", "IS", "IN", "ID", "IR", "IQ", "IE", "IL", "IT", "JP", "LI", "LU", "MY", "MT", "MX", "MA",
        "NL", "NZ", "NO", "PL", "PT", "PR", "RO", "RU", "SG", "ZA", "ES", "SE", "CH", "TR", "US"};
    for (std::size_t index = 0; index < CLASSIC_FLAGS.size(); ++index) {
        CAPTURE(CLASSIC_FLAGS[index], index);
        CHECK(http::country_flag_index(CLASSIC_FLAGS[index]) == static_cast<std::int32_t>(index));
    }
    CHECK(http::country_flag_index("UK") == 0);
    CHECK(http::country_flag_index("pl") == 37);
    CHECK(http::country_flag_index("SK") == 49);
    CHECK(http::country_flag_index("") == 49);

    CHECK(http::flag_index(0) == -1);
    CHECK(http::flag_index(1) == 0);
    CHECK(http::flag_index(49) == 48);
    CHECK(http::flag_index(http::UNKNOWN_FLAG) == 49);
    CHECK(http::flag_index(51) == -1);
    CHECK(http::flag_index(-1) == 49);

    CHECK_FALSE(http::listable_address(""));
    CHECK_FALSE(http::listable_address("0.0.0.0"));
    CHECK_FALSE(http::listable_address("127.0.0.1"));
    CHECK(http::listable_address(" 127.0.0.1"));
    CHECK(http::listable_address("127.0.0.2"));
    CHECK(http::listable_address("localhost"));
    CHECK(http::listable_address("no.address.for.you"));
}

TEST_CASE("ids of 40 bytes or more are kept as none", "[wormnet-http]") {
    CHECK(http::kept_id("123") == "123");
    CHECK(http::kept_id(std::string(39, '9')) == std::string(39, '9'));
    CHECK(http::kept_id(std::string(40, '9')).empty());
    CHECK(http::kept_id(std::string{'1', '2', '\0', '3'}) == "12");

    CHECK(http::kept_header_value("0") == "0");
    CHECK(http::kept_header_value(std::string(39, '9')) == std::string(39, '9'));
    CHECK(http::kept_header_value(std::string(40, '9')).empty());
    CHECK(http::kept_header_value(std::string_view("a\r\nb\x1F\0c", 7)) == "ab");
}

TEST_CASE("an answer's server information and ids", "[wormnet-http]") {
    const http::Response created = parse(
        "HTTP/1.1 200 OK\r\n"
        "SetGameId: : 1234\r\n"
        "setuserid: : 2\r\n"
        "PlayerLevel: : 0\r\n"
        "\r\n");
    CHECK(created.game_id == "1234");
    CHECK(created.user_id == "2");
    CHECK(created.player_level == "0");
    CHECK_FALSE(created.information);
    CHECK_FALSE(created.error);

    const http::Response informed = parse("HTTP/1.0 200 OK\r\nServerInformation: : Not now\r\nSetGameId: 5\r\n\r\n");
    CHECK(informed.information == "Not now");
    CHECK(informed.game_id == "5");
    CHECK_FALSE(parse("HTTP/1.0 200 OK\r\n\r\nSetGameId: : 1\r\n").game_id);
}
