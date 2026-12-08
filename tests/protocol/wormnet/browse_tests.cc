// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::Browser: whole rounds against a scripted server, every
// failure, the refresh times and the nick retries. No sockets: the test
// answers each request the browser makes.
#include <wh/protocol/wormnet/browse.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wormnet = wh::protocol::wormnet;
namespace http = wormnet::http;
namespace irc = wormnet::irc;
using wormnet::BrowseError;
using wormnet::Browser;
using wormnet::BrowseRequest;
using wormnet::BrowseStep;
using Requests = std::vector<BrowseRequest>;

namespace {

constexpr std::string_view LOGIN_ANSWER =
    "HTTP/1.1 200 OK\r\n"
    "SetUserId: : 2\r\n"
    "Set-Cookie: snooper=true\r\n"
    "\r\n"
    "<CONNECT 54.220.28.168>\r\n<MOTD>news</MOTD>";
constexpr std::string_view EMPTY_LIST = "HTTP/1.1 200 OK\r\n\r\n<GAMELISTSTART>\r\n<GAMELISTEND>\r\n";
constexpr std::string_view ONE_GAME =
    "HTTP/1.1 200 OK\r\n\r\n"
    "<GAMELISTSTART>\r\n"
    "<GAME Rope\xA0race Skipper 1.2.3.4 37 1 0 11 1686588496><BR>\r\n"
    "<GAMELISTEND>\r\n";
constexpr std::string_view CHANNELS =
    ":s 001 Worm :Welcome\r\n"
    ":s 321 Worm Channel :Users  Name\r\n"
    ":s 322 Worm #RopersHeaven 11 :00 ropes\r\n"
    ":s 322 Worm #AnythingGoes 27 :00 Open games\r\n"
    ":s 322 Worm #Help 11 :05 help\r\n"
    ":s 322 Worm #PartyTime 12 :00 party\r\n"
    ":s 323 Worm :End of /LIST\r\n";

std::vector<std::uint8_t> bytes(std::string_view text) {
    std::vector<std::uint8_t> data(text.size());
    std::ranges::transform(text, data.begin(), [](char letter) { return std::bit_cast<std::uint8_t>(letter); });
    return data;
}

wormnet::HttpGet get(std::string_view path) {
    const std::vector<http::Cookie> cookies{{"snooper", "true"}};
    return {"wormnet1.team17.com", 80,
            http::request_text("wormnet1.team17.com", 80, path, http::Edition::STEAM, cookies)};
}

wormnet::HttpGet login() {
    return {"wormnet1.team17.com", 80,
            http::request_text("wormnet1.team17.com", 80, http::login_path(), http::Edition::STEAM, {})};
}

wormnet::HttpGet game_list(std::string_view channel) { return get(http::game_list_path(channel)); }

wormnet::IrcConnect team17_irc() { return {"54.220.28.168", 6667}; }

wormnet::IrcSend send(std::string text) { return {std::move(text)}; }

std::vector<std::string> names(const Browser& browser) {
    std::vector<std::string> found;

    for (const auto& channel : browser.channels()) {
        found.push_back(channel.channel.name);
    }

    return found;
}

// A browser that logged in and is on IRC, its requests taken.
Browser on_irc(wormnet::BrowseOptions options = {}) {
    Browser browser(std::move(options));
    browser.refresh(0);
    browser.http_answered(bytes(LOGIN_ANSWER), 10);
    REQUIRE(browser.step() == BrowseStep::LISTING_CHANNELS);
    browser.take_requests();
    return browser;
}

// A browser that read the four channels' games at time 1000.
Browser listed() {
    Browser browser = on_irc();
    browser.irc_connected();
    browser.irc_received(bytes(CHANNELS), 20);
    browser.http_answered(bytes(EMPTY_LIST), 30);
    browser.http_answered(bytes(ONE_GAME), 40);
    browser.http_answered(bytes(EMPTY_LIST), 50);
    browser.http_answered(bytes(EMPTY_LIST), 1000);
    browser.take_requests();
    REQUIRE(browser.step() == BrowseStep::WAITING);
    return browser;
}

}  // namespace

TEST_CASE("a whole round", "[wormnet-browse]") {
    Browser browser(wormnet::BrowseOptions{});
    CHECK(browser.step() == BrowseStep::IDLE);
    CHECK_FALSE(browser.busy());
    CHECK(browser.updated() == -1);
    browser.tick(1'000'000);
    CHECK(browser.take_requests().empty());

    browser.refresh(0);
    CHECK(browser.step() == BrowseStep::LOGGING_IN);
    CHECK(browser.busy());
    CHECK(browser.take_requests() == Requests{login()});

    // Nothing else counts while logging in.
    browser.refresh(1);
    browser.irc_connected();
    browser.irc_received(bytes(CHANNELS), 1);
    browser.irc_failed(1);
    browser.tick(1'000'000);
    CHECK(browser.take_requests().empty());
    CHECK(browser.step() == BrowseStep::LOGGING_IN);

    browser.http_answered(bytes(LOGIN_ANSWER), 10);
    CHECK(browser.step() == BrowseStep::LISTING_CHANNELS);
    CHECK(browser.take_requests() == Requests{team17_irc()});

    // Nor do HTTP answers on IRC.
    browser.http_answered(bytes(LOGIN_ANSWER), 11);
    browser.http_failed(11);
    CHECK(browser.take_requests().empty());

    browser.irc_connected();
    CHECK(browser.take_requests() == Requests{send("PASS ELSILRACLIHP \r\nNICK Worm \r\n"
                                                   "USER Username hostname servername :-1 0 ?? 3.8.1 (Steam) \r\n")});

    // A PING is answered; other lines, empty ones and replies before the
    // welcome change nothing.
    browser.irc_received(bytes("PING :s\r\n\r\n:s 002 Worm :Your host\r\n:s 001 Worm :Welcome\r\n"), 15);
    CHECK(browser.take_requests() == Requests{send("PONG s \r\n"), send("list\r\n")});

    // A channel listed twice is the last one; the PING after the end is not
    // read.
    browser.irc_received(bytes(":s 321 Worm Channel :Users  Name\r\n"
                               ":s 322 Worm #RopersHeaven 11 :00 ropes\r\n"
                               ":s 322 Worm #AnythingGoes 27 :00 Open games\r\n"
                               ":s 322 Worm #Help 11 :05 help\r\n"
                               ":s 322 Worm #PartyTime 12 :00 party\r\n"
                               ":s 322 Worm\r\n"
                               ":s 322 Worm #PartyTime 13 :00 party time\r\n"
                               ":s 323 Worm :End of /LIST\r\n"
                               "PING :late\r\n"),
                         20);
    CHECK(browser.step() == BrowseStep::LISTING_GAMES);
    CHECK(browser.take_requests() == Requests{send("QUIT\r\n"), wormnet::IrcClose{}, game_list("#RopersHeaven")});
    CHECK(names(browser) == std::vector<std::string>{"#RopersHeaven", "#AnythingGoes", "#PartyTime", "#Help"});
    CHECK(browser.channels()[2].channel == irc::ListedChannel{"#PartyTime", 13, 0, "party time"});
    CHECK_FALSE(browser.channels()[0].games_read);

    // The IRC side ends here; its late events change nothing.
    browser.irc_connected();
    browser.irc_received(bytes("PING :x\r\n"), 21);
    browser.irc_failed(21);
    CHECK(browser.take_requests().empty());

    browser.http_answered(bytes(EMPTY_LIST), 30);
    CHECK(browser.take_requests() == Requests{game_list("#AnythingGoes")});
    browser.http_answered(bytes(ONE_GAME), 40);
    CHECK(browser.take_requests() == Requests{game_list("#PartyTime")});
    browser.http_answered(bytes("HTTP/1.1 500 Error\r\n\r\n"), 50);
    CHECK(browser.take_requests() == Requests{game_list("#Help")});
    browser.http_failed(1000);
    CHECK(browser.take_requests().empty());

    CHECK(browser.step() == BrowseStep::WAITING);
    CHECK_FALSE(browser.busy());
    CHECK(browser.error() == BrowseError::NONE);
    CHECK(browser.updated() == 1000);
    CHECK(browser.next_round() == 1000 + wormnet::GAME_LIST_INTERVAL);

    const auto& games = browser.channels();
    CHECK(games[0].games_read);
    CHECK(games[0].games.empty());
    REQUIRE(games[1].games.size() == 1);
    CHECK(games[1].games[0].name == "Rope\xA0race");
    CHECK(games[1].games[0].country() == "PL");
    CHECK_FALSE(games[2].games_read);
    CHECK_FALSE(games[3].games_read);

    // Answers between rounds change nothing.
    browser.http_answered(bytes(ONE_GAME), 1001);
    browser.http_failed(1001);
    CHECK(browser.take_requests().empty());
}

TEST_CASE("the games every minute, the channels every five", "[wormnet-browse]") {
    Browser browser = listed();
    browser.tick(1000 + wormnet::GAME_LIST_INTERVAL - 1);
    CHECK(browser.take_requests().empty());

    browser.tick(1000 + wormnet::GAME_LIST_INTERVAL);
    CHECK(browser.step() == BrowseStep::LISTING_GAMES);
    CHECK(browser.take_requests() == Requests{game_list("#RopersHeaven")});
    // A tick in the round does nothing.
    browser.tick(1'000'000);
    CHECK(browser.take_requests().empty());
    browser.http_answered(bytes(ONE_GAME), 61'100);
    browser.http_answered(bytes(EMPTY_LIST), 61'200);
    browser.http_answered(bytes(EMPTY_LIST), 61'300);
    browser.http_answered(bytes(EMPTY_LIST), 61'400);
    CHECK(browser.take_requests().size() == 3);
    CHECK(browser.channels()[0].games.size() == 1);
    CHECK(browser.channels()[1].games.empty());

    // Five minutes after the channel list, refresh() lists them again; the
    // channels still listed keep their games until their list is read.
    browser.refresh(20 + wormnet::CHANNEL_LIST_INTERVAL);
    CHECK(browser.take_requests() == Requests{team17_irc()});
    browser.irc_connected();
    browser.irc_received(bytes(":s 001 Worm :hi\r\n"
                               ":s 322 Worm #New 1 :03 new\r\n"
                               ":s 322 Worm #RopersHeaven 2 :00 ropes\r\n"
                               ":s 323 Worm :End\r\n"),
                         400'000);
    CHECK(names(browser) == std::vector<std::string>{"#RopersHeaven", "#New"});
    CHECK(browser.channels()[0].games.size() == 1);
    CHECK_FALSE(browser.channels()[1].games_read);

    browser.take_requests();
    browser.http_failed(400'001);
    browser.http_answered(bytes(EMPTY_LIST), 400'002);
    CHECK(browser.error() == BrowseError::NONE);
    CHECK(browser.channels()[0].games.size() == 1);
    CHECK(browser.channels()[1].games_read);
}

TEST_CASE("every game list failing is an unreachable server", "[wormnet-browse]") {
    Browser browser = listed();
    browser.refresh(2000);

    for (int channel = 0; channel < 4; ++channel) {
        browser.http_failed(2000);
    }

    CHECK(browser.error() == BrowseError::SERVER_UNREACHABLE);
    CHECK(browser.updated() == 2000);
    // The games read before stay.
    CHECK(browser.channels()[1].games.size() == 1);

    // The next round clears the error.
    browser.refresh(3000);
    CHECK(browser.error() == BrowseError::NONE);
}

TEST_CASE("a server without channels", "[wormnet-browse]") {
    Browser browser = on_irc();
    browser.irc_connected();
    browser.irc_received(bytes(":s 001 Worm :hi\r\n:s 323 Worm :End\r\n"), 50);
    CHECK(browser.step() == BrowseStep::WAITING);
    CHECK(browser.error() == BrowseError::NONE);
    CHECK(browser.channels().empty());
    CHECK(browser.updated() == 50);
}

TEST_CASE("Login.asp failing", "[wormnet-browse]") {
    Browser browser(wormnet::BrowseOptions{});
    browser.refresh(0);
    browser.http_failed(100);
    CHECK(browser.step() == BrowseStep::WAITING);
    CHECK(browser.error() == BrowseError::SERVER_UNREACHABLE);
    CHECK(browser.next_round() == 100 + wormnet::GAME_LIST_INTERVAL);
    browser.take_requests();

    // The next round logs in again.
    browser.tick(100 + wormnet::GAME_LIST_INTERVAL);
    CHECK(browser.take_requests() == Requests{login()});

    browser.http_answered(bytes("HTTP/1.1 200 OK\r\nFatalError: : You are banned\r\n\r\n"), 200);
    CHECK(browser.error() == BrowseError::SERVER_REFUSED);
    CHECK(browser.server_message() == "You are banned");

    browser.refresh(300);
    CHECK(browser.server_message().empty());
    browser.http_answered(bytes("HTTP/1.1 404 Not Found\r\n\r\n<CONNECT h>"), 400);
    CHECK(browser.error() == BrowseError::SERVER_REFUSED);
    CHECK(browser.server_message().empty());

    browser.refresh(500);
    browser.http_answered(bytes("HTTP/1.1 200 OK\r\n\r\n<MOTD>no server</MOTD>"), 600);
    CHECK(browser.error() == BrowseError::NO_IRC_SERVER);
    CHECK(browser.take_requests() == Requests{login(), login()});
}

TEST_CASE("the IRC side failing", "[wormnet-browse]") {
    SECTION("the connection fails: the next round logs in again") {
        Browser browser = on_irc();
        browser.irc_failed(500);
        CHECK(browser.error() == BrowseError::IRC_UNREACHABLE);
        CHECK(browser.take_requests() == Requests{wormnet::IrcClose{}});
        browser.refresh(600);
        // With the cookie the first login stored.
        CHECK(browser.take_requests() == Requests{get(http::login_path())});
    }

    SECTION("the server closes: the next round connects again") {
        Browser browser = on_irc();
        browser.irc_connected();
        browser.take_requests();
        browser.irc_failed(500);
        CHECK(browser.error() == BrowseError::IRC_CLOSED);
        CHECK(browser.take_requests() == Requests{wormnet::IrcClose{}});
        browser.refresh(600);
        CHECK(browser.take_requests() == Requests{team17_irc()});
    }

    SECTION("the server says ERROR") {
        Browser browser = on_irc();
        browser.irc_connected();
        browser.irc_received(bytes("ERROR :Closing Link\r\n"), 500);
        CHECK(browser.error() == BrowseError::IRC_CLOSED);
    }

    SECTION("the server bans the address") {
        Browser browser = on_irc();
        browser.irc_connected();
        browser.irc_received(bytes(":s 465 * :You are banned\r\n"), 500);
        CHECK(browser.error() == BrowseError::BANNED);
    }

    SECTION("the IRC side takes too long") {
        Browser browser = on_irc();
        browser.tick(10 + wormnet::IRC_TIME_LIMIT - 1);
        CHECK(browser.step() == BrowseStep::LISTING_CHANNELS);
        browser.tick(10 + wormnet::IRC_TIME_LIMIT);
        CHECK(browser.error() == BrowseError::TIMED_OUT);
        CHECK(browser.take_requests() == Requests{wormnet::IrcClose{}});
    }
}

TEST_CASE("a nick the server refuses", "[wormnet-browse]") {
    wormnet::BrowseOptions options;
    options.nick = "Skipper";
    Browser browser = on_irc(options);
    browser.irc_connected();
    browser.take_requests();

    browser.irc_received(bytes(":s 433 * Skipper :Nickname is already in use\r\n"
                               ":s 436 * Skipper1 :Nickname collision\r\n"),
                         20);
    CHECK(browser.take_requests() == Requests{send("NICK Skipper1 \r\n"), send("NICK Skipper2 \r\n")});

    // An erroneous nick gives way to the plain one, which stays.
    browser.irc_received(bytes(":s 432 * Skipper2 :Erroneous Nickname\r\n:s 433 * Worm3 :in use\r\n"), 30);
    CHECK(browser.take_requests() == Requests{send("NICK Worm3 \r\n"), send("NICK Worm4 \r\n")});

    for (int attempt = 5; attempt <= 9; ++attempt) {
        browser.irc_received(bytes(":s 433 * x :in use\r\n"), 40);
    }

    CHECK(browser.step() == BrowseStep::LISTING_CHANNELS);
    CHECK(browser.take_requests().back() == BrowseRequest{send("NICK Worm9 \r\n")});

    browser.irc_received(bytes(":s 433 * Worm9 :in use\r\n"), 50);
    CHECK(browser.error() == BrowseError::NICK_REFUSED);

    // The next round starts from the chosen nick again.
    browser.take_requests();
    browser.refresh(100);
    browser.irc_connected();
    const auto requests = browser.take_requests();
    REQUIRE(requests.size() == 2);
    CHECK(std::get<wormnet::IrcSend>(requests[1]).bytes.contains("NICK Skipper \r\n"));
}

TEST_CASE("the community server", "[wormnet-browse]") {
    wormnet::BrowseOptions options;
    options.host = std::string(wormnet::COMMUNITY_HOST);
    options.identity.edition = http::Edition::NONE;
    Browser browser(options);
    browser.refresh(0);
    browser.take_requests();
    browser.http_answered(bytes("HTTP/1.1 200 OK\r\nSet-Cookie: User=abc\r\n\r\n"
                                "<CONNECT wormnet.netIRCPASS=WORMNETabc>"),
                          10);
    CHECK(browser.take_requests() == Requests{wormnet::IrcConnect{"wormnet.net", 6667}});
    browser.irc_connected();
    CHECK(browser.take_requests() ==
          Requests{send("PASS WORMNETabc \r\nNICK Worm \r\nUSER Username hostname servername :-1 0 ?? 3.8.1 \r\n")});
    browser.irc_received(bytes(":s 001 Worm :hi\r\n:s 322 Worm #Help 3 :x\r\n:s 323 Worm :End\r\n"), 20);
    CHECK(browser.take_requests().back() ==
          BrowseRequest{wormnet::HttpGet{"wormnet.net", 80,
                                         "GET Http://wormnet.net:80/wormageddonweb/GameList.asp?Channel=Help "
                                         "HTTP/1.0\r\nUser-Agent: T17Client/3.8.1\r\nPragma: No-Cache\r\n"
                                         "Cookie: User=abc\r\n\r\n"}});
}
