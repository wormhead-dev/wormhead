// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::irc -- the IRC half of WormNET as the browse list and
// a hosted game use it: WA.exe 3.8.1's registration lines, PONG, LIST, JOIN,
// QUIT (including "Hosting a game: <name>"), line framing, and the replies
// they read.
//
// The lines sent are WA.exe's bytes (a space before every CR LF of PASS, NICK,
// USER and PONG; "list", "JOIN" and "QUIT" through without one). Lines received
// are split and parsed as RFC 1459 says, which WA.exe's parser agrees with for
// every line a server sends the list; WA.exe's quirks for broken lines are not
// kept: a line ends at LF (a CR before it is cut) and a line longer than
// the game's 510 bytes is dropped, where the game stops reading the
// connection for good.
#pragma once

#include <wh/protocol/wormnet/http.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::protocol::wormnet::irc {

// The longest line WA.exe takes, CR LF excluded.
inline constexpr std::size_t MAX_LINE_SIZE = 510;

// The longest nick the WormNET servers take (Team17's advertises NICKLEN=15).
inline constexpr std::size_t MAX_NICK_SIZE = 15;

// Splits a connection's bytes into lines, in any chunking.
class LineReader {
public:
    void push(std::span<const std::uint8_t> bytes);

    // The next whole line, without its line end.
    std::optional<std::string> next();

private:
    std::string pending_;
    std::size_t scanned_ = 0;
    bool overlong_ = false;
};

// The numeric replies the list and hosted game read. A server sends any three
// digits; the others are kept as they are.
enum class Numeric : int {
    WELCOME = 1,
    LIST_START = 321,
    LIST = 322,
    LIST_END = 323,
    NO_SUCH_CHANNEL = 403,
    TOO_MANY_CHANNELS = 405,
    ERRONEOUS_NICK = 432,
    NICK_IN_USE = 433,
    NICK_COLLISION = 436,
    BANNED = 465,
    CHANNEL_FULL = 471,
    INVITE_ONLY_CHANNEL = 473,
    BANNED_FROM_CHANNEL = 474,
    BAD_CHANNEL_KEY = 475,
};

// Whether the numeric refuses a JOIN.
[[nodiscard]] bool join_refused(Numeric numeric);

struct Message {
    // The prefix's nick (or server name): the text after ':' up to '!', '@'
    // or the space.
    std::string source;
    // The command or the three-digit numeric, as sent.
    std::string command;
    // The middle parameters and the trailing one, without its ':'.
    std::vector<std::string> parameters;

    friend bool operator==(const Message&, const Message&) = default;

    // The numeric's value, or nothing for a command.
    [[nodiscard]] std::optional<Numeric> numeric() const;
    // The parameter at `index`, or "" when there are fewer.
    [[nodiscard]] std::string_view parameter(std::size_t index) const;
};

// Nothing for an empty line or a prefix with no command after it.
std::optional<Message> parse_message(std::string_view line);

// What the realname tells other players: ":<flag> <rank> <country>
// 3.8.1<edition suffix>". The defaults are a player with no flag chosen, the
// first rank and no country.
struct Identity {
    std::int32_t flag = -1;
    std::int32_t rank = 0;
    std::string country = "??";
    http::Edition edition = http::Edition::STEAM;
};

// The highest rank the realname carries.
inline constexpr std::int32_t MAX_RANK = 11;

std::string realname(const Identity& identity);

// A nick the servers take from a player's name: the characters RFC 1459
// allows in a nick (letters, digits and []\`^{}|-_), at most 15, not starting
// with a digit or '-'; "Worm" when nothing is left.
std::string nick_from(std::string_view name);

// The same nick with `attempt` (1 to 9) in its last place, for a server that
// says the nick is taken.
std::string nick_attempt(std::string_view nick, int attempt);

// "PASS <password> \r\nNICK <nick> \r\nUSER Username hostname servername <realname> \r\n"
std::string registration(std::string_view password, std::string_view nick, const Identity& identity);
// "NICK <nick> \r\n"
std::string nick_line(std::string_view nick);
// "PONG <first parameter> \r\n"
std::string pong_line(const Message& ping);
// "list\r\n", as WA.exe's lobby asks for the channels.
std::string list_line();
// "JOIN #<channel>\r\n" (one leading '#' is kept if already present).
std::string join_line(std::string_view channel);
// "QUIT\r\n", as WA.exe leaves.
std::string quit_line();
// "QUIT :Hosting a game: <game_name>\r\n", stripping control bytes below 0x20.
std::string hosting_quit_line(std::string_view game_name);

// One channel of a LIST reply: "322 <me> <channel> <users> :<topic>".
struct ListedChannel {
    std::string name;
    std::int32_t users = 0;
    // The icon a topic that starts with a digit names, and the topic's text
    // after its first three bytes, as the channel list shows it: "00 Open
    // games" is icon 0, "Open games". A topic that does not start with a digit
    // is icon 0 and all text.
    std::int32_t icon = 0;
    std::string topic;

    friend bool operator==(const ListedChannel&, const ListedChannel&) = default;
};

// The channel of a 322 reply. The user count is the parameter read as a
// number, 0 when it is not one; the icon is the topic's leading digits
// (sscanf "%d"), at most 999999999.
std::optional<ListedChannel> listed_channel(const Message& message);

}  // namespace wh::protocol::wormnet::irc
