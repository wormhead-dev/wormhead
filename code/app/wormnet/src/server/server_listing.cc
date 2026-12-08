// SPDX-License-Identifier: GPL-3.0-or-later
#include <server/server_listing.hh>

#include <algorithm>
#include <iterator>
#include <utility>
#include <vector>

namespace wh::wormnet {

ServerListing::ServerListing(protocol::wormnet::ListingOptions&& options, std::int64_t now)
    : listing_(std::move(options)) {
    listing_.start(now);
    queue();
}

void ServerListing::update(std::int64_t now) {
    listing_.tick(now);
    if (request_) {
        const FetchState state = request_->update(now);
        if (state == FetchState::RUNNING) {
            return;
        }
        if (state == FetchState::ANSWERED) {
            // The address this machine asked from is the game's if it has
            // none, as WA.exe's HTTP connection fills it; through the proxy
            // the game has the proxy's.
            listing_.http_answered(request_->answer(), request_->local_address(), now);
        } else {
            listing_.http_failed(now);
        }
        request_.reset();
        queue();
    }
    if (!waiting_.empty()) {
        request_.emplace(waiting_.front(), now);
        waiting_.pop_front();
    }
}

void ServerListing::close_game() {
    listing_.close_game();
    queue();
}

void ServerListing::leave() {
    listing_.leave();
    queue();
}

void ServerListing::queue() {
    std::vector<protocol::wormnet::HttpGet> asked = listing_.take_requests();
    std::ranges::move(asked, std::back_inserter(waiting_));
}

}  // namespace wh::wormnet
