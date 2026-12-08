// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/protocol/wormnet/browse.hh>
#include <wh/protocol/wormnet/http.hh>
#include <wh/wormnet/listed_game.hh>
#include <wh/wormnet/server/listed_room.hh>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::wormnet {

class LanGames;
class ServerGames;

// How WormNET's side of the list stands. The local network's games are
// listed whatever it is.
enum class ListStatus : std::uint8_t {
    CONNECTING,    // the first read has not ended
    UP,            // the last read gave the games
    UNREACHABLE,   // the server, or its chat server, gave no answer
    REFUSED,       // the server said no: server_message() is its text, when it sent one
    NAME_REFUSED,  // the chat server took none of the nicks tried
    BANNED,        // the chat server refuses this address
};

struct GameListOptions {
    // WormNET's server, which the app names. With none, no server is asked
    // and WormNET's side of the list is UNREACHABLE.
    std::string host;
    std::uint16_t port = protocol::wormnet::http::DEFAULT_PORT;
    // The player's name; the nick WormNET sees is made from it.
    std::string name;
    // Where the local network is asked for its games: the app names the
    // broadcast (network::BROADCAST, protocol::lan::DISCOVERY_PORT), a test
    // a host of its own. With none, the local network is not asked.
    std::optional<network::Endpoint> local_query;
};

// The games to join: WormNET's rooms with the games of each, and the local
// network's games. WormNET's are read when the list starts, a minute after
// each read, and when refresh() asks; the local network is asked every two
// seconds.
// Nothing waits: update() moves the reads on by what the network has ready.
class GameList {
public:
    explicit GameList(const GameListOptions& options);
    ~GameList();

    GameList(const GameList&) = delete;
    GameList(GameList&&) = delete;
    GameList& operator=(const GameList&) = delete;
    GameList& operator=(GameList&&) = delete;

    // Once a frame. `now` is milliseconds on a steady clock.
    void update(std::int64_t now);

    // Reads WormNET's games again now, unless a read runs.
    void refresh(std::int64_t now);

    // WormNET's rooms, an empty one too: by the icon each topic names, then
    // in the server's order. They stay while a read runs, and go when one
    // fails.
    [[nodiscard]] const std::vector<ListedRoom>& rooms() const { return rooms_; }

    // The local network's games, as they were found.
    [[nodiscard]] std::span<const ListedGame> local_games() const { return std::span(games_).first(local_count_); }

    // Every game: the local network's, then each room's in the rooms' order.
    [[nodiscard]] const std::vector<ListedGame>& games() const { return games_; }

    [[nodiscard]] ListStatus status() const;

    // Whether a read of WormNET runs.
    [[nodiscard]] bool reading() const;

    // When WormNET's games were last read, -1 before the first time; and
    // when the next read starts by itself.
    [[nodiscard]] std::int64_t read_at() const;
    [[nodiscard]] std::int64_t next_read() const;

    [[nodiscard]] const std::string& server_message() const { return server_message_; }

private:
    void end_read();
    void list();

    std::unique_ptr<ServerGames> server_;
    std::unique_ptr<LanGames> lan_;
    std::vector<ListedRoom> rooms_;
    std::vector<ListedGame> games_;
    // How many of games_ are the local network's.
    std::size_t local_count_ = 0;
    bool started_ = false;
    bool read_once_ = false;
    protocol::wormnet::BrowseError error_ = protocol::wormnet::BrowseError::NONE;
    std::string server_message_;
};

}  // namespace wh::wormnet
