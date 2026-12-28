// SPDX-License-Identifier: GPL-3.0-or-later
#include <leaving_streams.hh>

#include <utility>

namespace wh::wormnet {

void LeavingStreams::add(network::TcpStream&& stream, std::int64_t now) {
    leaving_.push_back({.stream = std::move(stream), .give_up = now + LEAVING_TIME_LIMIT});
}

void LeavingStreams::update(std::int64_t now) {
    std::erase_if(leaving_, [now](Leaving& leaving) {
        const network::StreamState state = leaving.stream.update();
        static_cast<void>(leaving.stream.take_received());
        return state == network::StreamState::CLOSED || state == network::StreamState::FAILED || now >= leaving.give_up;
    });
}

}  // namespace wh::wormnet
