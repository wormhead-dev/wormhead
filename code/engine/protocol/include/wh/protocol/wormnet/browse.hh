// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::Browser -- the hosted games of every WormNET channel,
// read the way WA.exe 3.8.1 reads them, without its lobby: no server-list or
// login page, no channel joined, nothing hosted, no chat, nothing answered
// to other players.
//
// A round of the list:
//   1. Login.asp with an empty name (once per server, or again after it
//      failed): its <CONNECT> names the IRC server and its password.
//   2. IRC: PASS, NICK, USER as WA.exe sends them; "list" once the server
//      welcomes the nick; the 322 replies are the channels; at the 323 that
//      ends them, QUIT. A nick the server says is taken is tried again with
//      a digit in its last place, up to nine times.
//   3. GameList.asp for each channel in turn: its <GAME> rows.
// The games are read again a minute after a round ends (WA.exe's lobby timer
// 10) and the channels every five minutes (its "list" every 300 s), or when
// refresh() asks. A channel whose game list fails keeps the games it had.
//
// Sans I/O: the browser asks for connections and bytes (take_requests) and
// is told what came back; the caller owns the sockets, the clock and the
// HTTP time limit. Times are milliseconds on any steady clock.
#pragma once

#include <wh/protocol/wormnet/http.hh>
#include <wh/protocol/wormnet/irc.hh>
#include <wh/protocol/wormnet/page.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::protocol::wormnet {

// Team17's server, WA.exe's ServerList.htm.
inline constexpr std::string_view TEAM17_HOST = "wormnet1.team17.com";
// The community server (CommunityServerList.htm's choice on 2026-10-06).
inline constexpr std::string_view COMMUNITY_HOST = "wormnet.net";

inline constexpr std::int64_t GAME_LIST_INTERVAL = 60'000;
inline constexpr std::int64_t CHANNEL_LIST_INTERVAL = 300'000;
// How long the IRC side may take, from the connection asked for to the end of
// the channel list (WA.exe waits as long as the connection lasts).
inline constexpr std::int64_t IRC_TIME_LIMIT = 30'000;

struct BrowseOptions {
    std::string host{TEAM17_HOST};
    std::uint16_t port = http::DEFAULT_PORT;
    // The nick to list with, irc::nick_from a player's name.
    std::string nick{"Worm"};
    irc::Identity identity;
};

// Connect to host:port, send the request, read until the server closes, then
// call http_answered with every byte (at most http::max_response_size) or
// http_failed.
struct HttpGet {
    std::string host;
    std::uint16_t port = http::DEFAULT_PORT;
    std::string request;

    friend bool operator==(const HttpGet&, const HttpGet&) = default;
};

// Connect to the IRC server, then call irc_connected, irc_received with what
// arrives, and irc_failed when the connection fails or closes.
struct IrcConnect {
    std::string host;
    std::uint16_t port = page::DEFAULT_IRC_PORT;

    friend bool operator==(const IrcConnect&, const IrcConnect&) = default;
};

// Send these bytes on the IRC connection.
struct IrcSend {
    std::string bytes;

    friend bool operator==(const IrcSend&, const IrcSend&) = default;
};

// Close the IRC connection (after the bytes sent before it), if it is open.
struct IrcClose {
    friend bool operator==(const IrcClose&, const IrcClose&) = default;
};

using BrowseRequest = std::variant<HttpGet, IrcConnect, IrcSend, IrcClose>;

enum class BrowseStep : std::uint8_t {
    IDLE,              // refresh() has not been called
    LOGGING_IN,        // Login.asp asked for
    LISTING_CHANNELS,  // on IRC
    LISTING_GAMES,     // GameList.asp, one channel at a time
    WAITING,           // the round ended; the next starts at next_round()
};

enum class BrowseError : std::uint8_t {
    NONE,
    SERVER_UNREACHABLE,  // Login.asp, or every channel's GameList.asp, failed
    SERVER_REFUSED,      // Login.asp answered an error or no success
    NO_IRC_SERVER,       // Login.asp named no usable IRC server
    IRC_UNREACHABLE,     // the IRC connection failed
    IRC_CLOSED,          // the IRC server closed before the channel list ended
    NICK_REFUSED,        // every nick tried was taken or refused
    BANNED,              // the IRC server refused this address (465)
    TIMED_OUT,           // the IRC side took longer than irc_time_limit
};

struct ChannelGames {
    irc::ListedChannel channel;
    std::vector<page::GameRow> games;
    // False until a game list of this channel was read.
    bool games_read = false;

    friend bool operator==(const ChannelGames&, const ChannelGames&) = default;
};

class Browser {
public:
    explicit Browser(BrowseOptions options) : options_(std::move(options)), nick_(options_.nick) {}

    // Starts a round now, unless one is running. The channels are listed
    // again when they are five minutes old or not known yet.
    void refresh(std::int64_t now);
    // Starts the next round when its time came, and ends an IRC side that
    // took too long.
    void tick(std::int64_t now);

    void http_answered(std::span<const std::uint8_t> response, std::int64_t now);
    void http_failed(std::int64_t now);

    void irc_connected();
    void irc_received(std::span<const std::uint8_t> bytes, std::int64_t now);
    void irc_failed(std::int64_t now);

    // What to do, in order, since the last call.
    std::vector<BrowseRequest> take_requests();

    [[nodiscard]] BrowseStep step() const { return step_; }

    [[nodiscard]] bool busy() const { return step_ != BrowseStep::IDLE && step_ != BrowseStep::WAITING; }

    // Why the last round ended early, or NONE.
    [[nodiscard]] BrowseError error() const { return error_; }

    // The server's text for SERVER_REFUSED, when it sent one.
    [[nodiscard]] const std::string& server_message() const { return server_message_; }

    // The channels by icon, then in the server's order, with their games.
    [[nodiscard]] const std::vector<ChannelGames>& channels() const { return channels_; }

    // When the last round that read the games ended, -1 before one did.
    [[nodiscard]] std::int64_t updated() const { return updated_; }

    // When the next round starts by itself, while waiting.
    [[nodiscard]] std::int64_t next_round() const { return next_round_; }

private:
    void get(std::string_view path);
    void list_channels(std::int64_t now);
    void list_games();
    void next_game_list(std::int64_t now);
    void end_round(BrowseError error, std::int64_t now);
    void handle(const irc::Message& message, std::int64_t now);
    void end_channel_list(std::int64_t now);
    void try_nick(irc::Numeric numeric, std::int64_t now);

    BrowseOptions options_;
    std::vector<BrowseRequest> requests_;
    std::vector<http::Cookie> cookies_;
    std::optional<page::IrcServer> irc_server_;
    irc::LineReader lines_;
    bool irc_open_ = false;
    std::string nick_base_;
    std::string nick_;
    int nick_attempts_ = 0;
    std::vector<irc::ListedChannel> listed_;
    std::vector<ChannelGames> channels_;
    std::size_t game_index_ = 0;
    std::size_t game_lists_failed_ = 0;
    BrowseStep step_ = BrowseStep::IDLE;
    BrowseError error_ = BrowseError::NONE;
    std::string server_message_;
    std::int64_t irc_started_ = 0;
    std::int64_t channels_listed_ = -1;
    std::int64_t updated_ = -1;
    std::int64_t next_round_ = 0;
};

}  // namespace wh::protocol::wormnet
