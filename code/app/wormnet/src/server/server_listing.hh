// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <leaving_streams.hh>
#include <server/http_fetch.hh>

#include <wh/network/tcp_stream.hh>
#include <wh/protocol/wormnet/browse.hh>
#include <wh/protocol/wormnet/listing.hh>

#include <cstdint>
#include <deque>
#include <optional>

namespace wh::wormnet {

// A hosted game's place on WormNET's list, kept as
// protocol::wormnet::Listing keeps it, over the app's sockets: one HTTP
// request to the server at a time, and the IRC connection while joining the
// channel and creating the game.
class ServerListing {
public:
    // Asks the server to list the game.
    ServerListing(protocol::wormnet::ListingOptions&& options, std::int64_t now);

    void update(std::int64_t now);

    // The match starts, or the host leaves: the game is taken off the list.
    void close_game();
    void leave();

    [[nodiscard]] const protocol::wormnet::Listing& listing() const { return listing_; }

    // Whether an HTTP request runs or waits its turn, or a closing IRC
    // connection is still flushing after the listing ended.
    [[nodiscard]] bool busy() const {
        return request_.has_value() || !waiting_.empty() ||
               (listing_.step() == protocol::wormnet::ListingStep::ENDED && !leaving_.empty());
    }

private:
    void carry_out();
    void move_request(std::int64_t now);
    void move_chat(std::int64_t now);

    protocol::wormnet::Listing listing_;
    std::deque<protocol::wormnet::HttpGet> waiting_;
    std::optional<HttpFetch> request_;
    std::optional<network::TcpStream> chat_;
    bool chat_open_ = false;
    // IRC connections flushing their QUIT line before closing.
    LeavingStreams leaving_;
    // The time of the last update, for a connection told to close between two.
    std::int64_t now_;
};

}  // namespace wh::wormnet
