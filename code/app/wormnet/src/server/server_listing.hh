// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <server/http_fetch.hh>

#include <wh/protocol/wormnet/browse.hh>
#include <wh/protocol/wormnet/listing.hh>

#include <cstdint>
#include <deque>
#include <optional>

namespace wh::wormnet {

// A hosted game's place on WormNET's list, kept as
// protocol::wormnet::Listing keeps it, over the app's sockets: one request
// to the server at a time.
class ServerListing {
public:
    // Asks the server to list the game.
    ServerListing(protocol::wormnet::ListingOptions&& options, std::int64_t now);

    void update(std::int64_t now);

    // The match starts, or the host leaves: the game is taken off the list.
    void close_game();
    void leave();

    [[nodiscard]] const protocol::wormnet::Listing& listing() const { return listing_; }

    // Whether a request runs or waits its turn.
    [[nodiscard]] bool busy() const { return request_.has_value() || !waiting_.empty(); }

private:
    void queue();

    protocol::wormnet::Listing listing_;
    std::deque<protocol::wormnet::HttpGet> waiting_;
    std::optional<HttpFetch> request_;
};

}  // namespace wh::wormnet
