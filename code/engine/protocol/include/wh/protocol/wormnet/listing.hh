// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::Listing -- a hosted game on a WormNET server's list, as
// WA.exe 3.8.1 lists it and takes it off:
//   1. Login.asp with an empty name, as the browse list logs in: the server's
//      cookies, UserServerIdent (SetUserId), UserLevel (PlayerLevel), IRC
//      server (<CONNECT>), and the local address of the connection when the
//      game names none.
//   2. An address none, "0.0.0.0" or "127.0.0.1" is refused before anything
//      is listed.
//   3. When Login.asp named an IRC server: RequestChannelScheme.asp for the
//      channel, then IRC registration and JOIN #<channel> (with nick retries
//      on 432/433/436). If IRC fails, is refused, or times out, hosting falls
//      back to Create directly (joined() stays false).
//   4. Game.asp's Create (carrying cookies, UserLevel and UserServerIdent).
//      The host then waits: an answer with an Error or ServerInformation
//      header refuses the game; one with a SetGameId lists it under that id
//      and leaves IRC with "QUIT :Hosting a game: <name>"; anything else
//      waits out the 30 s from the Create, after which the game is not listed.
//   5. The game listed: its host starts the match, and Game.asp's Close
//      takes it off (an unranked game's fields); or its host leaves the
//      lobby, and Game.asp's Failed does.
// Not done: /open and /reopen, a ranked game's ids, the game result. A game
// left before its Create was answered is taken off with Failed once the
// answer gives its id.
//
// Sans I/O, as Browser: the listing asks for HTTP and IRC operations
// (take_requests) and is told what came back and from which local address.
// Times are milliseconds on any steady clock.
#pragma once

#include <wh/protocol/wormnet/browse.hh>
#include <wh/protocol/wormnet/http.hh>
#include <wh/protocol/wormnet/irc.hh>
#include <wh/protocol/wormnet/page.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::protocol::wormnet {

// How long the host waits for the Create's game id (30 s from the Create).
inline constexpr std::int64_t CREATE_TIME_LIMIT = 30'000;

struct ListingOptions {
    std::string host{TEAM17_HOST};
    std::uint16_t port = http::DEFAULT_PORT;
    http::Edition edition = http::Edition::STEAM;
    // The IRC realname identity sent when joining the channel.
    irc::Identity identity;
    // The game Create lists; an empty address is the local address of the
    // login's connection.
    http::CreateGame game;
};

enum class ListingStep : std::uint8_t {
    IDLE,        // start() has not been called
    LOGGING_IN,  // Login.asp asked for
    JOINING,     // channel scheme asked for or IRC channel join in flight
    CREATING,    // Create asked for; its game id awaited
    LISTED,      // the game is on the list under game_id()
    ENDED,       // not listed: refused, timed out, closed or left
};

enum class ListingError : std::uint8_t {
    NONE,
    SERVER_UNREACHABLE,  // Login.asp failed
    SERVER_REFUSED,      // Login.asp or Create answered an error
    UNLISTABLE_ADDRESS,  // the address is none, "0.0.0.0" or "127.0.0.1"
    TIMED_OUT,           // no game id within CREATE_TIME_LIMIT of the Create
};

class Listing {
public:
    explicit Listing(ListingOptions options) : options_(std::move(options)) {}

    // Logs in, joins the IRC channel when named, then creates the game; once only.
    void start(std::int64_t now);
    // Ends a timed-out IRC join (falling back to Create) or Create wait.
    void tick(std::int64_t now);

    // The answer to the last HTTP request, and the local address (dotted IPv4)
    // its connection was made from (empty when unknown).
    void http_answered(std::span<const std::uint8_t> response, std::string_view local_address, std::int64_t now);
    void http_failed(std::int64_t now);

    void irc_connected();
    void irc_received(std::span<const std::uint8_t> bytes, std::int64_t now);
    void irc_failed(std::int64_t now);

    // The match starts: the game is taken off with Close.
    void close_game();
    // The host leaves the lobby: the game is taken off with Failed.
    void leave();

    // What to do, in order, since the last call.
    std::vector<BrowseRequest> take_requests();

    [[nodiscard]] ListingStep step() const { return step_; }

    [[nodiscard]] ListingError error() const { return error_; }

    // The server's text for SERVER_REFUSED, when it sent one.
    [[nodiscard]] const std::string& server_message() const { return server_message_; }

    // The game id the players' joins name, and the host's user id, as WA.exe
    // keeps them (http::kept_id).
    [[nodiscard]] const std::string& game_id() const { return game_id_; }

    [[nodiscard]] const std::string& user_id() const { return user_id_; }

    // The address the Create named.
    [[nodiscard]] const std::string& address() const { return options_.game.address; }

    // The nick the Create named (updated if IRC retried a taken nick).
    [[nodiscard]] const std::string& nick() const { return options_.game.nick; }

    // Whether the host joined the IRC channel before sending Create.
    [[nodiscard]] bool joined() const { return joined_; }

private:
    enum class Waiting : std::uint8_t {
        NOTHING,
        LOGIN,
        SCHEME,
        CREATE,
        TAKE_OFF,
    };

    void get(std::string_view path);
    void connect_irc(std::int64_t now);
    void handle_irc(const irc::Message& message, std::int64_t now);
    void try_nick(irc::Numeric numeric, std::int64_t now);
    void leave_irc(std::string_view quit);
    void create(std::int64_t now);
    void created(const http::Response& answer);
    void end(ListingError error);

    ListingOptions options_;
    std::vector<BrowseRequest> requests_;
    std::vector<http::Cookie> cookies_;
    http::SessionHeaders headers_;
    std::optional<page::IrcServer> irc_server_;
    irc::LineReader lines_;
    bool on_irc_ = false;
    bool irc_open_ = false;
    bool joined_ = false;
    std::string nick_base_;
    std::string nick_;
    int nick_attempts_ = 0;
    std::int64_t irc_started_ = 0;
    ListingStep step_ = ListingStep::IDLE;
    ListingError error_ = ListingError::NONE;
    Waiting waiting_ = Waiting::NOTHING;
    std::string server_message_;
    std::string game_id_;
    std::string user_id_;
    std::int64_t created_ = 0;
    // The host left before the Create's answer.
    bool left_early_ = false;
};

}  // namespace wh::protocol::wormnet
