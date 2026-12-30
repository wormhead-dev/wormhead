// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>
#include <wh/protocol/lan/discovery.hh>
#include <wh/protocol/wormnat/control.hh>
#include <wh/protocol/wormnet/http.hh>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace wh::wormnet {

class LanRecord;
class ProxyLink;
class ServerListing;

// A hosted game on the local network.
struct HostedLocally {
    // Where the lists' queries are answered: the app names every address of
    // the machine and protocol::lan::DISCOVERY_PORT, a test a port of its own.
    network::Endpoint answer_at;
    // Where the game's record is sent as the game opens and as it starts:
    // the app names the broadcast. With none, the record is only an answer.
    std::optional<network::Endpoint> announce_at;
};

// The WormNAT2 proxy a game's players come through, which the app names.
struct WormnatProxy {
    std::string host;
    std::uint16_t port = protocol::wormnat::CONTROL_PORT;
};

// A hosted game on WormNET. Through a WormNAT2 proxy its players reach it
// with no port of the host's open to the internet; without one, they come
// straight to the game's port, which must be.
struct HostedOnWormnet {
    // WormNET's server, which the app names.
    std::string host;
    std::uint16_t port = protocol::wormnet::http::DEFAULT_PORT;
    // None: the game is hosted directly.
    std::optional<WormnatProxy> proxy;
    // Where WormNET lists a game hosted directly, which the app names as
    // WA.exe picks it (protocol::wormnet::hosting_address): the game's port
    // there. Empty: this machine's address on its connection to the server.
    std::string address;
    // The channel that lists the game, as "#AnythingGoes".
    std::string channel;
    // The host's two-letter ISO 3166-1 country code (as "PL"); empty when
    // none is known.
    std::string country{};
};

struct HostedGameOptions {
    // The game's name as the lists show it. Whoever hosts gives a game with
    // none typed its name, protocol::lan::default_game_name(): the time of
    // day in it is not this class's to know.
    std::string name;
    // The player's name; the nick the lists show is made from it.
    std::string player;
    // Whether the lists show the game as one that asks for a password.
    bool password = false;
    // Where players connect: the app names every address of the machine and
    // protocol::lan::DEFAULT_GAME_PORT. Left as it is, only this machine
    // reaches the game, on a port the system picks.
    network::Endpoint game_at{.address = network::LOOPBACK};
    // With neither, nobody is told of the game.
    std::optional<HostedLocally> local;
    std::optional<HostedOnWormnet> wormnet;
};

// A player who came to a hosted game: the connection, open, and the
// player's address as WA.exe's lobby takes it. That is the connection's
// other end, or this machine for a player through the proxy, whom WA.exe's
// WormNAT2 module hands on from the machine itself.
struct HostedPlayer {
    network::TcpStream connection;
    std::uint32_t address = network::LOOPBACK;
};

enum class HostedStatus : std::uint8_t {
    REACHING_PROXY,  // the proxy is asked for the game's port there
    LISTING,         // WormNET is asked to list the game
    OPEN,            // players join
    STARTED,         // the match plays: nobody joins
    FAILED,          // the game did not open: error() tells why
    CLOSED,
};

// Whether a hosted game is still reaching the proxy or listing on WormNET.
[[nodiscard]] constexpr bool is_opening(HostedStatus status) {
    return status == HostedStatus::REACHING_PROXY || status == HostedStatus::LISTING;
}

enum class HostedError : std::uint8_t {
    NONE,
    PORT_TAKEN,           // the game's port did not open
    LIST_PORT_TAKEN,      // the port the local network's lists ask did not open
    PROXY_UNREACHABLE,    // no connection to the proxy, or it ended before the game opened
    PROXY_REFUSED,        // the proxy gave the game no port
    PROXY_TIMED_OUT,      // the proxy gave no port in half a minute
    WORMNET_UNREACHABLE,  // the server gave no answer
    WORMNET_REFUSED,      // the server said no: server_message() is its text, when it sent one
    WORMNET_TIMED_OUT,    // the server did not list the game in its time
    NO_ADDRESS,           // a game hosted directly has no address to list: none, 0.0.0.0 or 127.0.0.1
};

// A game the player hosts: its port, where players connect; its record on
// the local network; and on WormNET its port at the proxy, when it has one,
// and its place on the server's list. The ports open first, then the proxy
// gives its port, then the server lists the game, and then players join.
// Nothing waits: update() moves each of them on by what the network has
// ready.
class HostedGame {
public:
    // `now` is milliseconds on a steady clock, here and below.
    HostedGame(const HostedGameOptions& options, std::int64_t now);
    ~HostedGame();

    HostedGame(const HostedGame&) = delete;
    HostedGame(HostedGame&&) = delete;
    HostedGame& operator=(const HostedGame&) = delete;
    HostedGame& operator=(HostedGame&&) = delete;

    // Once a frame.
    void update(std::int64_t now);

    // The match starts: the game's port closes, WormNET takes the game off
    // its list, and the local network is told it started.
    void start();

    // The host leaves: every port closes, and WormNET takes the game off its
    // list. That takes update() until telling_wormnet() is false, also as
    // the app quits: a game destroyed before then stays on the list until
    // the server drops it.
    void close();

    [[nodiscard]] HostedStatus status() const { return status_; }

    [[nodiscard]] bool opening() const { return is_opening(status_); }

    [[nodiscard]] HostedError error() const { return error_; }

    [[nodiscard]] const std::string& server_message() const { return server_message_; }

    // Where WormNET lists a game hosted directly, once it is asked to: the
    // address the players connect to. Empty through the proxy.
    [[nodiscard]] std::string_view listed_address() const;

    // Whether the proxy's connection ended while the game was open or
    // played: the players in the game stay, and no more come through it.
    [[nodiscard]] bool proxy_lost() const;

    // This machine's port where players connect, once it opened.
    [[nodiscard]] std::uint16_t port() const { return port_; }

    // The port assigned by the WormNAT2 proxy, once it gave one.
    [[nodiscard]] std::optional<std::uint16_t> proxy_port() const;

    // Whether the host joined the WormNET IRC channel before listing the game.
    [[nodiscard]] bool wormnet_joined_channel() const;

    // Whether WormNET is still being told that the game started or ended;
    // update() carries the word on until it is not.
    [[nodiscard]] bool telling_wormnet() const;

    // The id a player's join names, once the game is open: WormNET's for the
    // game, or the local network's for every game.
    [[nodiscard]] std::string_view game_id() const;

    // The host's nick as the lists show it, made from the player's name.
    [[nodiscard]] const std::string& nick() const { return nick_; }

    // The next player, while the game is open: one who connected to the
    // game's port, or one through the proxy.
    [[nodiscard]] std::optional<HostedPlayer> take_player();

private:
    void follow_proxy(const HostedOnWormnet& wormnet, const WormnatProxy& through, std::int64_t now);
    void follow_listing();
    // WormNET is asked to list the game at `address`, with `port` there.
    void list(const HostedOnWormnet& wormnet, const std::string& address, std::int32_t port, std::int64_t now);
    void open();
    void fail(HostedError error);
    void shut();
    [[nodiscard]] protocol::lan::Game record() const;

    // The texts as the lists take them, in WormNET's code page.
    std::string nick_;
    std::string name_;
    bool password_;
    std::optional<HostedOnWormnet> wormnet_;
    std::optional<network::TcpListener> listener_;
    std::uint16_t port_ = network::ANY_PORT;
    std::unique_ptr<LanRecord> local_;
    std::unique_ptr<ProxyLink> proxy_;
    std::unique_ptr<ServerListing> listing_;
    HostedStatus status_ = HostedStatus::OPEN;
    HostedError error_ = HostedError::NONE;
    std::string server_message_;
};

}  // namespace wh::wormnet
