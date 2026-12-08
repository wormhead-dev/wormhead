// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::Listing: a hosted game listed, taken off at the start or
// on leaving, and every way it is not listed, against a scripted server. No
// sockets: the test answers each request the listing makes.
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
using wormnet::Listing;
using wormnet::ListingError;
using wormnet::ListingStep;

namespace {

constexpr std::string_view HOST = "wormnet.example";
constexpr std::string_view LOCAL_ADDRESS = "192.168.1.10";
constexpr std::string_view LOGIN_ANSWER =
    "HTTP/1.1 200 OK\r\n"
    "SetUserId: : 2\r\n"
    "Set-Cookie: snooper=true\r\n"
    "\r\n"
    "<CONNECT 54.220.28.168>\r\n";
constexpr std::string_view CREATED =
    "HTTP/1.1 200 OK\r\n"
    "SetGameId: : 1234\r\n"
    "\r\n";
constexpr std::string_view CREATE_PATH =
    "Game.asp?Cmd=Create&Name=Rope%20race&HostIP=192.168.1.10&Nick=Worm&Pwd=1&Chan=AnythingGoes&Loc=-1&Type="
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

// The request for `path`, with the cookies the server set.
wormnet::HttpGet get(std::string_view path, bool cookies = true) {
    std::vector<http::Cookie> jar;

    if (cookies) {
        jar.push_back({"snooper", "true"});
    }

    return {std::string(HOST), http::DEFAULT_PORT,
            http::request_text(HOST, http::DEFAULT_PORT, path, http::Edition::STEAM, jar)};
}

// The login answered, from the local address.
void log_in(Listing& listing, std::string_view local_address = LOCAL_ADDRESS) {
    listing.start(0);
    REQUIRE(listing.take_requests() == std::vector{get(http::login_path(), false)});
    listing.http_answered(bytes(LOGIN_ANSWER), local_address, 100);
}

// Logged in and listed under 1234.
void listed(Listing& listing) {
    log_in(listing);
    REQUIRE(listing.take_requests() == std::vector{get(CREATE_PATH)});
    REQUIRE(listing.step() == ListingStep::CREATING);
    listing.http_answered(bytes(CREATED), LOCAL_ADDRESS, 200);
    REQUIRE(listing.step() == ListingStep::LISTED);
}

}  // namespace

TEST_CASE("a game listed, then taken off at the start", "[wormnet-listing]") {
    Listing listing(options());
    CHECK(listing.step() == ListingStep::IDLE);
    listed(listing);
    CHECK(listing.error() == ListingError::NONE);
    CHECK(listing.game_id() == "1234");
    CHECK(listing.user_id() == "2");
    CHECK(listing.address() == LOCAL_ADDRESS);
    CHECK(listing.take_requests().empty());

    // Once only.
    listing.start(300);
    CHECK(listing.take_requests().empty());

    listing.close_game();
    CHECK(listing.step() == ListingStep::ENDED);
    CHECK(listing.error() == ListingError::NONE);
    CHECK(listing.take_requests() ==
          std::vector{get("Game.asp?Cmd=Close&GameID=1234&Name=Rope%20race&HostID=&GuestID=&GameType=0")});
    listing.http_answered(bytes("HTTP/1.1 200 OK\r\n\r\n"), LOCAL_ADDRESS, 400);
    listing.close_game();
    listing.leave();
    CHECK(listing.take_requests().empty());
}

TEST_CASE("a listed game left from its lobby", "[wormnet-listing]") {
    Listing listing(options());
    listed(listing);
    listing.leave();
    CHECK(listing.step() == ListingStep::ENDED);
    CHECK(listing.take_requests() == std::vector{get("Game.asp?Cmd=Failed&GameID=1234&UserID=2")});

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
    log_in(listing, "127.0.0.1");
    CHECK(listing.take_requests() ==
          std::vector{get("Game.asp?Cmd=Create&Name=Rope%20race&HostIP=no.address.for.you:17012&Nick=Worm&Pwd=1&Chan="
                          "AnythingGoes&Loc=-1&Type=1686568960")});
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
        log_in(listing);
        static_cast<void>(listing.take_requests());
        listing.http_answered(bytes(answer), LOCAL_ADDRESS, 200);
        CHECK(listing.step() == ListingStep::ENDED);
        CHECK(listing.error() == ListingError::SERVER_REFUSED);
        CHECK(listing.server_message() == "No hosting here");
        CHECK(listing.game_id().empty());
    }
}

TEST_CASE("a Create without a game id times out after 30 s", "[wormnet-listing]") {
    for (const std::string_view answer :
         {"HTTP/1.1 200 OK\r\nSetGameId: : \r\n\r\n", "HTTP/1.1 200 OK\r\n\r\n", "failed"}) {
        Listing listing(options());
        listing.tick(100'000);
        CHECK(listing.step() == ListingStep::IDLE);
        log_in(listing);
        static_cast<void>(listing.take_requests());

        if (answer == "failed") {
            listing.http_failed(200);
        } else {
            listing.http_answered(bytes(answer), LOCAL_ADDRESS, 200);
        }

        // Timer 7 counts from the Create, made at the login's answer (100).
        listing.tick(100 + wormnet::CREATE_TIME_LIMIT);
        CHECK(listing.step() == ListingStep::CREATING);
        listing.tick(100 + wormnet::CREATE_TIME_LIMIT + 1);
        CHECK(listing.step() == ListingStep::ENDED);
        CHECK(listing.error() == ListingError::TIMED_OUT);
        CHECK(listing.take_requests().empty());
    }
}

TEST_CASE("a game left or timed out before its Create came back is taken off", "[wormnet-listing]") {
    Listing left(options());
    log_in(left);
    static_cast<void>(left.take_requests());
    left.leave();
    CHECK(left.step() == ListingStep::ENDED);
    CHECK(left.error() == ListingError::NONE);
    left.http_answered(bytes(CREATED), LOCAL_ADDRESS, 200);
    CHECK(left.step() == ListingStep::ENDED);
    CHECK(left.take_requests() == std::vector{get("Game.asp?Cmd=Failed&GameID=1234&UserID=2")});

    Listing late(options());
    log_in(late);
    static_cast<void>(late.take_requests());
    late.tick(100 + wormnet::CREATE_TIME_LIMIT + 1);
    CHECK(late.error() == ListingError::TIMED_OUT);
    late.http_answered(bytes(CREATED), LOCAL_ADDRESS, 40'000);
    CHECK(late.take_requests() == std::vector{get("Game.asp?Cmd=Failed&GameID=1234&UserID=2")});

    // One whose Create got no id is not taken off.
    for (const std::string_view answer : {"HTTP/1.1 200 OK\r\n\r\n", "HTTP/1.1 200 OK\r\nSetGameId: : \r\n\r\n"}) {
        Listing nothing(options());
        log_in(nothing);
        static_cast<void>(nothing.take_requests());
        nothing.leave();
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
}

TEST_CASE("a game id of 40 bytes is listed as none", "[wormnet-listing]") {
    Listing listing(options());
    log_in(listing);
    static_cast<void>(listing.take_requests());
    const std::string long_id(40, '7');
    listing.http_answered(bytes("HTTP/1.1 200 OK\r\nSetGameId: : " + long_id + "\r\n\r\n"), LOCAL_ADDRESS, 200);
    CHECK(listing.step() == ListingStep::LISTED);
    CHECK(listing.game_id().empty());
    listing.close_game();
    CHECK(listing.take_requests() ==
          std::vector{get("Game.asp?Cmd=Close&GameID=&Name=Rope%20race&HostID=&GuestID=&GameType=0")});
}
