// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::Listing: a hosted game listed (with channel scheme,
// IRC join, and session headers), taken off at the start or on leaving, and
// every fallback or refusal, against a scripted server. No sockets: the test
// answers each request the listing makes.
#include <wh/protocol/wormnet/listing.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace wormnet = wh::protocol::wormnet;
namespace http = wormnet::http;
namespace irc = wormnet::irc;
using wormnet::BrowseRequest;
using wormnet::HttpGet;
using wormnet::IrcClose;
using wormnet::IrcConnect;
using wormnet::IrcSend;
using wormnet::Listing;
using wormnet::ListingError;
using wormnet::ListingStep;
using Requests = std::vector<BrowseRequest>;

namespace {

constexpr std::string_view HOST = "wormnet.example";
constexpr std::string_view IRC_HOST = "54.220.28.168";
constexpr std::string_view LOCAL_ADDRESS = "192.168.1.10";
constexpr std::string_view LOGIN_ANSWER =
    "HTTP/1.1 200 OK\r\n"
    "SetUserId: : 2\r\n"
    "PlayerLevel: : 0\r\n"
    "Set-Cookie: snooper=true\r\n"
    "\r\n"
    "<CONNECT 54.220.28.168>\r\n";
constexpr std::string_view LOGIN_NO_IRC =
    "HTTP/1.1 200 OK\r\n"
    "SetUserId: : 2\r\n"
    "PlayerLevel: : 0\r\n"
    "Set-Cookie: snooper=true\r\n"
    "\r\n";
constexpr std::string_view EMPTY_OK = "HTTP/1.1 200 OK\r\n\r\n";
constexpr std::string_view CREATED =
    "HTTP/1.1 200 OK\r\n"
    "SetGameId: : 1234\r\n"
    "\r\n";
constexpr std::string_view SCHEME_PATH = "RequestChannelScheme.asp?Channel=AnythingGoes";
constexpr std::string_view CREATE_PATH =
    "Game.asp?Cmd=Create&Name=Rope\xA0race&HostIP=192.168.1.10&Nick=Worm&Pwd=1&Chan=AnythingGoes&Loc=-1&Type="
    "1686568960";

std::vector<std::uint8_t> bytes(std::string_view text) {
    std::vector<std::uint8_t> data(text.size());
    std::ranges::transform(text, data.begin(), [](char letter) { return std::bit_cast<std::uint8_t>(letter); });
    return data;
}

wormnet::ListingOptions options() {
    wormnet::ListingOptions made;
    made.host = std::string(HOST);
    made.game.name = "Rope race";
    made.game.nick = "Worm";
    made.game.password = true;
    made.game.channel = "#AnythingGoes";
    return made;
}

// The request for `path`, with the cookies and session headers Login.asp set.
BrowseRequest get(std::string_view path, bool session = true) {
    std::vector<http::Cookie> jar;
    http::SessionHeaders headers;

    if (session) {
        jar.push_back({"snooper", "true"});
        headers.user_level = "0";
        headers.user_server_ident = "2";
    }

    return HttpGet{std::string(HOST), http::DEFAULT_PORT,
                   http::request_text(HOST, http::DEFAULT_PORT, path, http::Edition::STEAM, jar, headers)};
}

// Login answered from the local address.
void log_in(Listing& listing, std::string_view local_address = LOCAL_ADDRESS, std::string_view answer = LOGIN_ANSWER) {
    listing.start(0);
    REQUIRE(listing.take_requests() == Requests{get(http::login_path(), false)});
    listing.http_answered(bytes(answer), local_address, 100);
}

// Login, RequestChannelScheme.asp, IRC connect and registration sent.
void connect_irc(Listing& listing, std::string_view local_address = LOCAL_ADDRESS) {
    log_in(listing, local_address);
    REQUIRE(listing.step() == ListingStep::JOINING);
    REQUIRE(listing.take_requests() == Requests{get(SCHEME_PATH)});
    listing.http_answered(bytes(EMPTY_OK), local_address, 120);
    REQUIRE(listing.take_requests() == Requests{IrcConnect{std::string(IRC_HOST), wormnet::page::DEFAULT_IRC_PORT}});
    listing.irc_connected();
    REQUIRE(listing.take_requests() == Requests{IrcSend{irc::registration("ELSILRACLIHP", "Worm", {})}});
}

// Logged in, channel joined on IRC, and Create sent at t=150.
void join_and_create(Listing& listing, std::string_view local_address = LOCAL_ADDRESS) {
    connect_irc(listing, local_address);
    listing.irc_received(bytes(":s 001 Worm :Welcome\r\n"), 130);
    REQUIRE(listing.take_requests() == Requests{IrcSend{"JOIN #AnythingGoes\r\n"}});
    listing.irc_received(bytes(":worm!Username@127.0.0.1 JOIN :#AnythingGoes\r\n"), 150);
    REQUIRE(listing.joined());
    REQUIRE(listing.step() == ListingStep::CREATING);
}

// Logged in, joined, and listed under 1234.
void listed(Listing& listing) {
    join_and_create(listing);
    REQUIRE(listing.take_requests() == Requests{get(CREATE_PATH)});
    listing.http_answered(bytes(CREATED), LOCAL_ADDRESS, 200);
    REQUIRE(listing.step() == ListingStep::LISTED);
    REQUIRE(listing.take_requests() == Requests{IrcSend{"QUIT :Hosting a game: Rope race\r\n"}, IrcClose{}});
}

}  // namespace

TEST_CASE("a game listed via IRC join, then taken off at the start", "[wormnet-listing]") {
    Listing listing(options());
    CHECK(listing.step() == ListingStep::IDLE);
    CHECK_FALSE(listing.joined());
    listed(listing);
    CHECK(listing.error() == ListingError::NONE);
    CHECK(listing.game_id() == "1234");
    CHECK(listing.user_id() == "2");
    CHECK(listing.address() == LOCAL_ADDRESS);
    CHECK(listing.nick() == "Worm");
    CHECK(listing.joined());
    CHECK(listing.take_requests().empty());

    // Once only.
    listing.start(300);
    CHECK(listing.take_requests().empty());

    listing.close_game();
    CHECK(listing.step() == ListingStep::ENDED);
    CHECK(listing.error() == ListingError::NONE);
    CHECK(listing.take_requests() ==
          Requests{get("Game.asp?Cmd=Close&GameID=1234&Name=Rope\xA0race&HostID=&GuestID=&GameType=0")});
    listing.http_answered(bytes(EMPTY_OK), LOCAL_ADDRESS, 400);
    listing.close_game();
    listing.leave();
    CHECK(listing.take_requests().empty());
}

TEST_CASE("a listed game left from its lobby", "[wormnet-listing]") {
    Listing listing(options());
    listed(listing);
    listing.leave();
    CHECK(listing.step() == ListingStep::ENDED);
    CHECK(listing.take_requests() ==
          Requests{get("Game.asp?Cmd=Close&GameID=1234&Name=Rope\xA0race&HostID=&GuestID=&GameType=0")});

    // Whether the server took it off is not looked at.
    listing.http_failed(300);
    CHECK(listing.step() == ListingStep::ENDED);
    CHECK(listing.error() == ListingError::NONE);
    CHECK(listing.take_requests().empty());
}

TEST_CASE("the game's own address, and the port beside it", "[wormnet-listing]") {
    wormnet::ListingOptions own = options();
    own.game.address = "no.address.for.you";
    own.game.port = 17012;
    Listing listing(own);
    // The loopback address the login came from does not matter.
    join_and_create(listing, "127.0.0.1");
    CHECK(listing.take_requests() ==
          Requests{get("Game.asp?Cmd=Create&Name=Rope\xA0race&HostIP=no.address.for.you:17012&Nick=Worm&Pwd=1&Chan="
                       "AnythingGoes&Loc=-1&Type=1686568960")});
}

TEST_CASE("Login without a CONNECT tag creates directly without IRC", "[wormnet-listing]") {
    Listing listing(options());
    log_in(listing, LOCAL_ADDRESS, LOGIN_NO_IRC);
    CHECK(listing.step() == ListingStep::CREATING);
    CHECK_FALSE(listing.joined());
    CHECK(listing.take_requests() == Requests{get(CREATE_PATH)});
    listing.http_answered(bytes(CREATED), LOCAL_ADDRESS, 200);
    CHECK(listing.step() == ListingStep::LISTED);
    CHECK(listing.take_requests().empty());
}

TEST_CASE("a failed channel scheme request still proceeds to IRC join", "[wormnet-listing]") {
    Listing listing(options());
    log_in(listing);
    REQUIRE(listing.take_requests() == Requests{get(SCHEME_PATH)});
    // Tick during scheme fetch does not time out IRC before it connects.
    listing.tick(100'000);
    CHECK(listing.step() == ListingStep::JOINING);
    // Spurious IRC calls before IrcConnect are ignored.
    listing.irc_connected();
    listing.irc_received(bytes("PING :s\r\n"), 110);
    listing.irc_failed(110);
    CHECK(listing.take_requests().empty());

    listing.http_failed(120);
    CHECK(listing.step() == ListingStep::JOINING);
    CHECK(listing.take_requests() == Requests{IrcConnect{std::string(IRC_HOST), wormnet::page::DEFAULT_IRC_PORT}});
}

TEST_CASE("IRC nick collisions and erroneous nicks retry and update the listed nick", "[wormnet-listing]") {
    wormnet::ListingOptions custom = options();
    custom.game.nick = "Ola";
    custom.game.channel = "AnythingGoes";
    Listing listing(custom);
    log_in(listing);
    REQUIRE(listing.take_requests() == Requests{get(SCHEME_PATH)});
    listing.http_answered(bytes(EMPTY_OK), LOCAL_ADDRESS, 120);
    REQUIRE(listing.take_requests() == Requests{IrcConnect{std::string(IRC_HOST), wormnet::page::DEFAULT_IRC_PORT}});
    listing.irc_connected();
    REQUIRE(listing.take_requests() == Requests{IrcSend{irc::registration("ELSILRACLIHP", "Ola", {})}});

    // Duplicate irc_connected() while already open does nothing.
    listing.irc_connected();
    CHECK(listing.take_requests().empty());

    // Blank lines, unknown numerics, PING, another player's JOIN, a wrong-channel
    // JOIN, and a malformed JOIN without a channel parameter are all ignored.
    listing.irc_received(bytes("\r\n:s 375 Ola :MOTD\r\nPING :wormnet\r\n"
                               ":Other!u@h JOIN :#AnythingGoes\r\n"
                               ":Ola!u@h JOIN :#Lobby\r\n"
                               ":Ola!u@h JOIN\r\n"),
                         125);
    CHECK(listing.step() == ListingStep::JOINING);
    CHECK_FALSE(listing.joined());
    CHECK(listing.take_requests() == Requests{IrcSend{"PONG wormnet \r\n"}});

    // 433 -> Ola1, 436 -> Ola2, 432 -> resets base to Worm -> Worm3.
    listing.irc_received(bytes(":s 433 * Ola :taken\r\n"), 130);
    CHECK(listing.take_requests() == Requests{IrcSend{"NICK Ola1 \r\n"}});
    listing.irc_received(bytes(":s 436 * Ola1 :collision\r\n"), 135);
    CHECK(listing.take_requests() == Requests{IrcSend{"NICK Ola2 \r\n"}});
    listing.irc_received(bytes(":s 432 * Ola2 :bad\r\n"), 140);
    CHECK(listing.take_requests() == Requests{IrcSend{"NICK Worm3 \r\n"}});

    listing.irc_received(bytes(":s 001 Worm3 :Welcome\r\n:Worm3!u@h JOIN :#AnythingGoes\r\n"), 150);
    CHECK(listing.step() == ListingStep::CREATING);
    CHECK(listing.joined());
    CHECK(listing.nick() == "Worm3");
    CHECK(listing.take_requests() ==
          Requests{IrcSend{"JOIN #AnythingGoes\r\n"},
                   get("Game.asp?Cmd=Create&Name=Rope\xA0race&HostIP=192.168.1.10&Nick=Worm3&Pwd=1&Chan=AnythingGoes&"
                       "Loc=-1&Type=1686568960")});
}

TEST_CASE("oversized or control-byte PlayerLevel and SetUserId are bounded and sanitized", "[wormnet-listing]") {
    const std::string dirty_login =
        "HTTP/1.1 200 OK\r\n"
        "SetUserId: : 2\rX\r\n"
        "PlayerLevel: : " +
        std::string(40, '9') +
        "\r\n"
        "Set-Cookie: snooper=true\r\n"
        "\r\n";
    Listing listing(options());
    log_in(listing, LOCAL_ADDRESS, dirty_login);
    CHECK(listing.step() == ListingStep::CREATING);
    const std::vector<http::Cookie> jar{{"snooper", "true"}};
    const http::SessionHeaders expected_headers{.user_level = "", .user_server_ident = "2X"};
    CHECK(listing.take_requests() ==
          Requests{HttpGet{
              std::string(HOST), http::DEFAULT_PORT,
              http::request_text(HOST, http::DEFAULT_PORT, CREATE_PATH, http::Edition::STEAM, jar, expected_headers)}});
}

TEST_CASE("IRC failures, refusals, and timeouts fall back to Create", "[wormnet-listing]") {
    SECTION("ten nick refusals") {
        Listing listing(options());
        connect_irc(listing);
        for (int attempt = 1; attempt <= 9; ++attempt) {
            listing.irc_received(bytes(":s 433 * Worm :taken\r\n"), 130 + attempt);
            REQUIRE(listing.take_requests().size() == 1);
        }
        listing.irc_received(bytes(":s 433 * Worm9 :taken\r\n"), 150);
        CHECK(listing.step() == ListingStep::CREATING);
        CHECK_FALSE(listing.joined());
        CHECK(listing.nick() == "Worm");
        CHECK(listing.take_requests() == Requests{IrcSend{"QUIT\r\n"}, IrcClose{}, get(CREATE_PATH)});
    }

    SECTION("banned on IRC") {
        Listing listing(options());
        connect_irc(listing);
        listing.irc_received(bytes(":s 465 Worm :banned\r\n"), 150);
        CHECK(listing.step() == ListingStep::CREATING);
        CHECK_FALSE(listing.joined());
        CHECK(listing.take_requests() == Requests{IrcSend{"QUIT\r\n"}, IrcClose{}, get(CREATE_PATH)});
    }

    SECTION("JOIN refused") {
        Listing listing(options());
        connect_irc(listing);
        listing.irc_received(bytes(":s 474 Worm #AnythingGoes :banned\r\n"), 150);
        CHECK(listing.step() == ListingStep::CREATING);
        CHECK_FALSE(listing.joined());
        CHECK(listing.take_requests() == Requests{IrcSend{"QUIT\r\n"}, IrcClose{}, get(CREATE_PATH)});
    }

    SECTION("IRC ERROR while joining") {
        Listing listing(options());
        connect_irc(listing);
        listing.irc_received(bytes("ERROR :Closing Link\r\n"), 150);
        CHECK(listing.step() == ListingStep::CREATING);
        CHECK_FALSE(listing.joined());
        CHECK(listing.take_requests() == Requests{IrcClose{}, get(CREATE_PATH)});
    }

    SECTION("IRC socket failed before connect") {
        Listing listing(options());
        log_in(listing);
        static_cast<void>(listing.take_requests());
        listing.http_answered(bytes(EMPTY_OK), LOCAL_ADDRESS, 120);
        static_cast<void>(listing.take_requests());
        listing.irc_failed(150);
        CHECK(listing.step() == ListingStep::CREATING);
        CHECK_FALSE(listing.joined());
        CHECK(listing.take_requests() == Requests{IrcClose{}, get(CREATE_PATH)});
    }

    SECTION("IRC timed out after connect") {
        Listing listing(options());
        connect_irc(listing);
        listing.tick(120 + wormnet::IRC_TIME_LIMIT - 1);
        CHECK(listing.step() == ListingStep::JOINING);
        listing.tick(120 + wormnet::IRC_TIME_LIMIT);
        CHECK(listing.step() == ListingStep::CREATING);
        CHECK_FALSE(listing.joined());
        CHECK(listing.take_requests() == Requests{IrcSend{"QUIT\r\n"}, IrcClose{}, get(CREATE_PATH)});
    }

    SECTION("IRC timed out before connect") {
        Listing listing(options());
        log_in(listing);
        static_cast<void>(listing.take_requests());
        listing.http_answered(bytes(EMPTY_OK), LOCAL_ADDRESS, 120);
        static_cast<void>(listing.take_requests());
        listing.tick(120 + wormnet::IRC_TIME_LIMIT);
        CHECK(listing.step() == ListingStep::CREATING);
        CHECK_FALSE(listing.joined());
        CHECK(listing.take_requests() == Requests{IrcClose{}, get(CREATE_PATH)});
    }
}

TEST_CASE("IRC traffic while waiting for Create", "[wormnet-listing]") {
    SECTION("PING answered, other lines ignored, irc_connected ignored, irc_failed closes quietly") {
        Listing listing(options());
        join_and_create(listing);
        static_cast<void>(listing.take_requests());
        listing.irc_connected();
        listing.irc_received(bytes("PING :keepalive\r\n:other!u@h PRIVMSG #AnythingGoes :hi\r\n"), 160);
        CHECK(listing.take_requests() == Requests{IrcSend{"PONG keepalive \r\n"}});
        listing.irc_failed(170);
        CHECK(listing.step() == ListingStep::CREATING);
        CHECK(listing.take_requests() == Requests{IrcClose{}});
    }

    SECTION("IRC ERROR during Create closes quietly") {
        Listing listing(options());
        join_and_create(listing);
        static_cast<void>(listing.take_requests());
        listing.irc_received(bytes("ERROR :dropped\r\n"), 170);
        CHECK(listing.step() == ListingStep::CREATING);
        CHECK(listing.take_requests() == Requests{IrcClose{}});
    }
}

TEST_CASE("an address WA.exe does not list", "[wormnet-listing]") {
    for (const std::string_view address : {"127.0.0.1", "0.0.0.0", ""}) {
        Listing listing(options());
        log_in(listing, address);
        CHECK(listing.step() == ListingStep::ENDED);
        CHECK(listing.error() == ListingError::UNLISTABLE_ADDRESS);
        CHECK(listing.take_requests().empty());
    }
}

TEST_CASE("the login failing or refused", "[wormnet-listing]") {
    Listing unreachable(options());
    unreachable.start(0);
    static_cast<void>(unreachable.take_requests());
    unreachable.http_failed(100);
    CHECK(unreachable.step() == ListingStep::ENDED);
    CHECK(unreachable.error() == ListingError::SERVER_UNREACHABLE);

    Listing refused(options());
    refused.start(0);
    static_cast<void>(refused.take_requests());
    refused.http_answered(bytes("HTTP/1.1 200 OK\r\nError: : Banned\r\n\r\n"), LOCAL_ADDRESS, 100);
    CHECK(refused.error() == ListingError::SERVER_REFUSED);
    CHECK(refused.server_message() == "Banned");
    CHECK(refused.take_requests().empty());

    Listing missing(options());
    missing.start(0);
    static_cast<void>(missing.take_requests());
    missing.http_answered(bytes("HTTP/1.1 404 Not Found\r\n\r\n"), LOCAL_ADDRESS, 100);
    CHECK(missing.error() == ListingError::SERVER_REFUSED);
    CHECK(missing.server_message().empty());
}

TEST_CASE("a Create the server refuses", "[wormnet-listing]") {
    for (const std::string_view answer : {"HTTP/1.1 200 OK\r\nError: : No hosting here\r\nSetGameId: : 9\r\n\r\n",
                                          "HTTP/1.1 200 OK\r\nServerInformation: : No hosting here\r\n\r\n"}) {
        Listing listing(options());
        join_and_create(listing);
        static_cast<void>(listing.take_requests());
        listing.http_answered(bytes(answer), LOCAL_ADDRESS, 200);
        CHECK(listing.step() == ListingStep::ENDED);
        CHECK(listing.error() == ListingError::SERVER_REFUSED);
        CHECK(listing.server_message() == "No hosting here");
        CHECK(listing.game_id().empty());
        CHECK(listing.take_requests() == Requests{IrcSend{"QUIT\r\n"}, IrcClose{}});
    }
}

TEST_CASE("a Create without a game id times out after 30 s", "[wormnet-listing]") {
    for (const std::string_view answer :
         {"HTTP/1.1 200 OK\r\nSetGameId: : \r\n\r\n", "HTTP/1.1 200 OK\r\n\r\n", "failed"}) {
        Listing listing(options());
        listing.tick(100'000);
        CHECK(listing.step() == ListingStep::IDLE);
        join_and_create(listing);
        static_cast<void>(listing.take_requests());

        if (answer == "failed") {
            listing.http_failed(200);
        } else {
            listing.http_answered(bytes(answer), LOCAL_ADDRESS, 200);
        }

        // Counts from the Create, sent at JOIN (150).
        listing.tick(150 + wormnet::CREATE_TIME_LIMIT);
        CHECK(listing.step() == ListingStep::CREATING);
        listing.tick(150 + wormnet::CREATE_TIME_LIMIT + 1);
        CHECK(listing.step() == ListingStep::ENDED);
        CHECK(listing.error() == ListingError::TIMED_OUT);
        CHECK(listing.take_requests() == Requests{IrcSend{"QUIT\r\n"}, IrcClose{}});
    }
}

TEST_CASE("a game left or timed out before its Create came back is taken off", "[wormnet-listing]") {
    Listing left(options());
    join_and_create(left);
    static_cast<void>(left.take_requests());
    left.leave();
    CHECK(left.step() == ListingStep::ENDED);
    CHECK(left.error() == ListingError::NONE);
    CHECK(left.take_requests() == Requests{IrcSend{"QUIT\r\n"}, IrcClose{}});
    left.http_answered(bytes(CREATED), LOCAL_ADDRESS, 200);
    CHECK(left.step() == ListingStep::ENDED);
    CHECK(left.take_requests() ==
          Requests{get("Game.asp?Cmd=Close&GameID=1234&Name=Rope\xA0race&HostID=&GuestID=&GameType=0")});

    Listing late(options());
    join_and_create(late);
    static_cast<void>(late.take_requests());
    late.tick(150 + wormnet::CREATE_TIME_LIMIT + 1);
    CHECK(late.error() == ListingError::TIMED_OUT);
    CHECK(late.take_requests() == Requests{IrcSend{"QUIT\r\n"}, IrcClose{}});
    late.http_answered(bytes(CREATED), LOCAL_ADDRESS, 40'000);
    CHECK(late.take_requests() ==
          Requests{get("Game.asp?Cmd=Close&GameID=1234&Name=Rope\xA0race&HostID=&GuestID=&GameType=0")});

    // One whose Create got no id is not taken off.
    for (const std::string_view answer : {"HTTP/1.1 200 OK\r\n\r\n", "HTTP/1.1 200 OK\r\nSetGameId: : \r\n\r\n"}) {
        Listing nothing(options());
        join_and_create(nothing);
        static_cast<void>(nothing.take_requests());
        nothing.leave();
        static_cast<void>(nothing.take_requests());
        nothing.http_answered(bytes(answer), LOCAL_ADDRESS, 200);
        CHECK(nothing.take_requests().empty());
    }

    // One left while logging in never creates the game.
    for (const bool answered : {true, false}) {
        Listing early(options());
        early.start(0);
        static_cast<void>(early.take_requests());
        early.leave();

        if (answered) {
            early.http_answered(bytes(LOGIN_ANSWER), LOCAL_ADDRESS, 100);
        } else {
            early.http_failed(100);
        }

        CHECK(early.take_requests().empty());
        CHECK(early.step() == ListingStep::ENDED);
        CHECK(early.error() == ListingError::NONE);
    }

    // One left while fetching the channel scheme never connects to IRC.
    for (const bool answered : {true, false}) {
        Listing early_scheme(options());
        log_in(early_scheme);
        static_cast<void>(early_scheme.take_requests());
        early_scheme.leave();

        if (answered) {
            early_scheme.http_answered(bytes(EMPTY_OK), LOCAL_ADDRESS, 120);
        } else {
            early_scheme.http_failed(120);
        }

        CHECK(early_scheme.take_requests().empty());
        CHECK(early_scheme.step() == ListingStep::ENDED);
        CHECK(early_scheme.error() == ListingError::NONE);
    }

    // One left while joining IRC quits IRC and never creates the game.
    Listing early_irc(options());
    connect_irc(early_irc);
    early_irc.leave();
    CHECK(early_irc.step() == ListingStep::ENDED);
    CHECK(early_irc.take_requests() == Requests{IrcSend{"QUIT\r\n"}, IrcClose{}});
}

TEST_CASE("a game id of 40 bytes is listed as none", "[wormnet-listing]") {
    Listing listing(options());
    join_and_create(listing);
    static_cast<void>(listing.take_requests());
    const std::string long_id(40, '7');
    listing.http_answered(bytes("HTTP/1.1 200 OK\r\nSetGameId: : " + long_id + "\r\n\r\n"), LOCAL_ADDRESS, 200);
    CHECK(listing.step() == ListingStep::LISTED);
    CHECK(listing.game_id().empty());
    CHECK(listing.take_requests() == Requests{IrcSend{"QUIT :Hosting a game: Rope race\r\n"}, IrcClose{}});
    listing.close_game();
    CHECK(listing.take_requests() ==
          Requests{get("Game.asp?Cmd=Close&GameID=&Name=Rope\xA0race&HostID=&GuestID=&GameType=0")});
}
