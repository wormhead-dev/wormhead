// SPDX-License-Identifier: GPL-3.0-or-later
#include <server/proxy_link.hh>

#include <algorithm>
#include <utility>

namespace wh::wormnet {

namespace {

namespace wormnat = protocol::wormnat;

using network::StreamState;

}  // namespace

ProxyLink::ProxyLink(std::string&& host, std::uint16_t port, std::int64_t now)
    : host_(std::move(host))
    , control_(std::in_place, std::string(host_), port)
    , give_up_(now + PROXY_PORT_LIMIT) {}

void ProxyLink::update(std::int64_t now, bool taking) {
    if (control_) {
        read(*control_, now);
    }
    reach_players(taking);
}

std::optional<network::TcpStream> ProxyLink::take_player() {
    const auto waiting = std::ranges::find_if(
        players_, [](const network::TcpStream& player) { return player.state() == StreamState::OPEN; });
    if (waiting == players_.end()) {
        return std::nullopt;
    }
    network::TcpStream player = std::move(*waiting);
    players_.erase(waiting);
    return player;
}

void ProxyLink::read(network::TcpStream& control, std::int64_t now) {
    const StreamState state = control.update();
    words_.received(control.take_received());
    const bool ended = state == StreamState::CLOSED || state == StreamState::FAILED;

    if (step_ == ProxyStep::REACHING) {
        if (words_.step() == wormnat::ControlStep::OPEN) {
            step_ = ProxyStep::OPEN;
        } else if (words_.step() == wormnat::ControlStep::REFUSED) {
            end(ProxyStep::REFUSED);
        } else if (ended) {
            end(ProxyStep::UNREACHABLE);
        } else if (now >= give_up_) {
            end(ProxyStep::TIMED_OUT);
        }
    }
    if (step_ == ProxyStep::OPEN && ended) {
        end(ProxyStep::LOST);
    }
}

void ProxyLink::reach_players(bool taking) {
    if (!taking) {
        // A game that takes nobody lets go of the players who came for it.
        players_.clear();
    }
    while (const std::optional<std::uint16_t> port = words_.take_player()) {
        if (taking && players_.size() < MOST_ARRIVING) {
            players_.emplace_back(std::string(host_), *port);
        }
    }

    // One who waits to be taken is left as it is: what it reads is for
    // whoever takes it.
    for (network::TcpStream& player : players_) {
        if (player.state() != StreamState::OPEN) {
            player.update();
        }
    }
    std::erase_if(players_, [](const network::TcpStream& player) {
        return player.state() == StreamState::CLOSED || player.state() == StreamState::FAILED;
    });
}

void ProxyLink::end(ProxyStep step) {
    step_ = step;
    control_.reset();
}

}  // namespace wh::wormnet
