// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::Listing -- a hosted game on a WormNET server's list, as
// WA.exe 3.8.1 lists it and takes it off, without its lobby's IRC side:
//   1. Login.asp with an empty name, as the browse list logs in (WA.exe's
//      host logged in long before, with its player's name): the server's
//      cookies, and the local address of the connection when the game names
//      none.
//   2. An address none, "0.0.0.0" or "127.0.0.1" is refused before anything
//      is listed.
//   3. Game.asp's Create. The host then waits: an answer with an Error
//      or ServerInformation header refuses the game; one with a SetGameId
//      lists it, under that id; anything else (no id, no answer) waits out
//      the 30 s from the Create, after which the game is not listed.
//   4. The game listed: its host starts the match, and Game.asp's Close
//      takes it off (an unranked game's
//      fields); or its host leaves the lobby, and Game.asp's Failed does
//      (as its loading dialog closes).
// Not done: the IRC side (the channel joined before, the QUIT "Hosting a
// game: <name>" once listed), /open and /reopen, a ranked game's ids, the
// game result. A game left before its Create was answered is taken off with
// Failed once the answer gives its id (WA.exe's lobby has no such case).
//
// Sans I/O, as Browser: the listing asks for HTTP requests (take_requests),
// one at a time, and is told what came back and from which local address.
// Times are milliseconds on any steady clock.
#pragma once

#include <wh/protocol/wormnet/browse.hh>
#include <wh/protocol/wormnet/http.hh>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::protocol::wormnet {

// How long the host waits for the Create's game id (0x7530 ms, from the
// Create).
inline constexpr std::int64_t CREATE_TIME_LIMIT = 30'000;

struct ListingOptions {
    std::string host{TEAM17_HOST};
    std::uint16_t port = http::DEFAULT_PORT;
    http::Edition edition = http::Edition::STEAM;
    // The game Create lists; an empty address is the local address of the
    // login's connection.
    http::CreateGame game;
};

enum class ListingStep : std::uint8_t {
    IDLE,        // start() has not been called
    LOGGING_IN,  // Login.asp asked for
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

    // Logs in, then creates the game; once only.
    void start(std::int64_t now);
    // Ends a Create whose game id did not come in time.
    void tick(std::int64_t now);

    // The answer to the last request, and the local address (dotted IPv4)
    // its connection was made from (empty when unknown).
    void http_answered(std::span<const std::uint8_t> response, std::string_view local_address, std::int64_t now);
    void http_failed(std::int64_t now);

    // The match starts: the game is taken off with Close.
    void close_game();
    // The host leaves the lobby: the game is taken off with Failed.
    void leave();

    // The requests to make, in order, since the last call.
    std::vector<HttpGet> take_requests();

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

private:
    enum class Waiting : std::uint8_t {
        NOTHING,
        LOGIN,
        CREATE,
        TAKE_OFF,
    };

    void get(std::string_view path);
    void create(std::string_view local_address, std::int64_t now);
    void created(const http::Response& answer);
    void end(ListingError error);

    ListingOptions options_;
    std::vector<HttpGet> requests_;
    std::vector<http::Cookie> cookies_;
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
