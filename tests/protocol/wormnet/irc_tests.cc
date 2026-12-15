// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::irc: the lines WA.exe sends, the framing and the
// channel list's replies.
#include <wh/protocol/wormnet/irc.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace irc = wh::protocol::wormnet::irc;
namespace http = wh::protocol::wormnet::http;
using Lines = std::vector<std::string>;

namespace {

std::vector<std::uint8_t> bytes(std::string_view text) {
    std::vector<std::uint8_t> data(text.size());
    std::ranges::transform(text, data.begin(), [](char letter) { return std::bit_cast<std::uint8_t>(letter); });
    return data;
}

void push(irc::LineReader& reader, std::string_view text) { reader.push(bytes(text)); }

Lines drain(irc::LineReader& reader) {
    Lines lines;

    for (auto line = reader.next(); line; line = reader.next()) {
        lines.push_back(line.value());
    }

    return lines;
}

irc::Message parsed(std::string_view line) {
    const auto message = irc::parse_message(line);
    REQUIRE(message);
    return message.value();
}

}  // namespace

TEST_CASE("lines arrive in any chunking", "[wormnet-irc]") {
    irc::LineReader reader;
    CHECK_FALSE(reader.next());
    push(reader, "PING :a\r");
    CHECK(drain(reader).empty());
    push(reader, "\n:s 001 me :hi\r\nlf only\nlast");
    CHECK(drain(reader) == Lines{"PING :a", ":s 001 me :hi", "lf only"});
    push(reader, "\r\n\r\n");
    CHECK(drain(reader) == Lines{"last", ""});
}

TEST_CASE("a line longer than WA.exe's is dropped", "[wormnet-irc]") {
    irc::LineReader reader;
    const std::string longest(irc::MAX_LINE_SIZE, 'x');
    push(reader, longest + "\r\n" + longest + "y\r\nnext\r\n");
    CHECK(drain(reader) == Lines{longest, "next"});

    // One that arrives in pieces is dropped as it grows, and the line after
    // it is whole.
    push(reader, std::string(300, 'a'));
    CHECK(drain(reader).empty());
    push(reader, std::string(300, 'a'));
    CHECK(drain(reader).empty());
    push(reader, "tail\r\nafter\r\n");
    CHECK(drain(reader) == Lines{"after"});
}

TEST_CASE("a message's parts", "[wormnet-irc]") {
    const irc::Message list = parsed(":wormnet1.team17.com 322 WnProbe2890 #AnythingGoes 27 :00 Open games");
    CHECK(list.source == "wormnet1.team17.com");
    CHECK(list.command == "322");
    CHECK(list.numeric() == irc::Numeric::LIST);
    CHECK(list.parameters == std::vector<std::string>{"WnProbe2890", "#AnythingGoes", "27", "00 Open games"});
    CHECK(list.parameter(3) == "00 Open games");
    CHECK(list.parameter(4).empty());

    const irc::Message ping = parsed("PING :wormnet1.team17.com");
    CHECK(ping.source.empty());
    CHECK_FALSE(ping.numeric());
    CHECK(ping.parameters == std::vector<std::string>{"wormnet1.team17.com"});

    CHECK(parsed(":nick!user@host PRIVMSG #c :a  b ").source == "nick");
    CHECK(parsed(":nick@host NOTICE x").source == "nick");
    CHECK(parsed("  QUIT  ").parameters.empty());
    CHECK(parsed("MODE a  b :").parameters == std::vector<std::string>{"a", "b", ""});
    CHECK_FALSE(parsed("12 x").numeric());
    CHECK_FALSE(parsed("1a2 x").numeric());
    CHECK(parsed("001").numeric() == irc::Numeric::WELCOME);
    CHECK(parsed("375").numeric() == static_cast<irc::Numeric>(375));  // one the list does not read

    CHECK_FALSE(irc::parse_message(""));
    CHECK_FALSE(irc::parse_message("   "));
    CHECK_FALSE(irc::parse_message(":server"));
    CHECK_FALSE(irc::parse_message(":server  "));
}

TEST_CASE("the registration is WA.exe's bytes", "[wormnet-irc]") {
    // The lines Team17's server accepted (2026-10-06).
    CHECK(irc::registration("ELSILRACLIHP", "WnProbe2890", {}) ==
          "PASS ELSILRACLIHP \r\n"
          "NICK WnProbe2890 \r\n"
          "USER Username hostname servername :-1 0 ?? 3.8.1 (Steam) \r\n");

    irc::Identity player;
    player.flag = 37;
    player.rank = 5;
    player.country = "PL";
    CHECK(irc::realname(player) == ":37 5 PL 3.8.1 (Steam)");
    player.rank = 12;
    player.edition = http::Edition::NONE;
    CHECK(irc::realname(player) == ":37 11 PL 3.8.1");
    player.rank = -3;
    player.edition = http::Edition::CD;
    CHECK(irc::realname(player) == ":37 -3 PL 3.8.1 (CD)");
}

TEST_CASE("the other lines sent", "[wormnet-irc]") {
    CHECK(irc::nick_line("Worm2") == "NICK Worm2 \r\n");
    CHECK(irc::pong_line(parsed("PING :wormnet1.team17.com")) == "PONG wormnet1.team17.com \r\n");
    CHECK(irc::pong_line(parsed("PING")) == "PONG  \r\n");
    CHECK(irc::list_line() == "list\r\n");
    CHECK(irc::join_line("#AnythingGoes") == "JOIN #AnythingGoes\r\n");
    CHECK(irc::join_line("AnythingGoes") == "JOIN #AnythingGoes\r\n");
    CHECK(irc::quit_line() == "QUIT\r\n");
    CHECK(irc::hosting_quit_line("Rope race") == "QUIT :Hosting a game: Rope race\r\n");
    CHECK(irc::hosting_quit_line(std::string_view("A\r\nB\0C\x1F!", 8)) == "QUIT :Hosting a game: ABC!\r\n");
}

TEST_CASE("join-refusal numerics", "[wormnet-irc]") {
    for (const irc::Numeric refused :
         {irc::Numeric::NO_SUCH_CHANNEL, irc::Numeric::TOO_MANY_CHANNELS, irc::Numeric::CHANNEL_FULL,
          irc::Numeric::INVITE_ONLY_CHANNEL, irc::Numeric::BANNED_FROM_CHANNEL, irc::Numeric::BAD_CHANNEL_KEY}) {
        CHECK(irc::join_refused(refused));
    }

    CHECK_FALSE(irc::join_refused(irc::Numeric::WELCOME));
    CHECK_FALSE(irc::join_refused(irc::Numeric::BANNED));
}

TEST_CASE("a nick from a player's name", "[wormnet-irc]") {
    CHECK(irc::nick_from("Skipper") == "Skipper");
    CHECK(irc::nick_from("The Ropers!") == "TheRopers");
    CHECK(irc::nick_from("[CPU]_x-y`^{}|\\") == "[CPU]_x-y`^{}|\\");
    CHECK(irc::nick_from("12-Worms") == "Worms");
    CHECK(irc::nick_from("-1a") == "a");
    CHECK(irc::nick_from("abcdefghijklmnopqrst") == "abcdefghijklmno");
    CHECK(irc::nick_from("\xC5\xBB\xC3\xB3\xC5\x82w") == "w");
    CHECK(irc::nick_from("") == "Worm");
    CHECK(irc::nick_from("!!!") == "Worm");
}

TEST_CASE("a nick tried again", "[wormnet-irc]") {
    CHECK(irc::nick_attempt("Worm", 1) == "Worm1");
    CHECK(irc::nick_attempt("abcdefghijklmno", 9) == "abcdefghijklmn9");
    CHECK(irc::nick_attempt("a", 0) == "a1");
    CHECK(irc::nick_attempt("a", 12) == "a9");
}

TEST_CASE("a channel of the LIST", "[wormnet-irc]") {
    const auto channel = irc::listed_channel(parsed(":s 322 me #AnythingGoes 27 :00 Open games"));
    CHECK(channel == irc::ListedChannel{"#AnythingGoes", 27, 0, "Open games"});
    CHECK(irc::listed_channel(parsed(":s 322 me #Help 11 :05 Ask here")).value().icon == 5);
    // Always three bytes skipped; up to nine digits read.
    CHECK(irc::listed_channel(parsed(":s 322 me #c 1 :5 Discuss")) == irc::ListedChannel{"#c", 1, 5, "iscuss"});
    CHECK(irc::listed_channel(parsed(":s 322 me #c 1 :0005 y")) == irc::ListedChannel{"#c", 1, 5, "5 y"});
    CHECK(irc::listed_channel(parsed(":s 322 me #c 1 :12345678901 z")).value().icon == 123456789);
    CHECK(irc::listed_channel(parsed(":s 322 me #c 1 :07")) == irc::ListedChannel{"#c", 1, 7, ""});
    CHECK(irc::listed_channel(parsed(":s 322 me #c 1 :007")) == irc::ListedChannel{"#c", 1, 7, ""});
    CHECK(irc::listed_channel(parsed(":s 322 me #c x :+5 x")) == irc::ListedChannel{"#c", 0, 0, "+5 x"});
    CHECK(irc::listed_channel(parsed(":s 322 me #c 3")) == irc::ListedChannel{"#c", 3, 0, ""});

    CHECK_FALSE(irc::listed_channel(parsed(":s 322 me")));
    CHECK_FALSE(irc::listed_channel(parsed(":s 321 me Channel :Users  Name")));
    CHECK_FALSE(irc::listed_channel(parsed("PRIVMSG #c 1 :x")));
}
