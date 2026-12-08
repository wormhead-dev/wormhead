// SPDX-License-Identifier: GPL-3.0-or-later
#include <lan_games.hh>

#include <algorithm>
#include <cstdint>
#include <utility>

namespace wh::wormnet {

namespace {

namespace lan = protocol::lan;

// The most one update reads, so a flood cannot hold a frame.
constexpr int ANSWERS_PER_UPDATE = 64;

constexpr std::uint32_t LOOPBACK_NET = 127;
constexpr int NET_SHIFT = 24;

// Where the socket is: every address of the machine, as WA's own query, so
// the hosts' answers reach it by any network. A query that stays on this
// machine needs this machine alone, and opens nothing to the network.
network::Endpoint socket_place(network::Endpoint ask_at) {
    const bool local = (ask_at.address >> NET_SHIFT) == LOOPBACK_NET;
    return {.address = local ? network::LOOPBACK : network::ANY_ADDRESS, .port = network::ANY_PORT};
}

}  // namespace

bool LanGames::update(std::int64_t now) {
    if (now >= next_query_) {
        ask(now);
    }
    const bool answered = read(now);
    const bool forgot = forget(now);
    return answered || forgot;
}

void LanGames::ask(std::int64_t now) {
    next_query_ = now + lan::QUERY_INTERVAL_MS;
    if (!socket_) {
        auto opened = network::UdpSocket::open(socket_place(ask_at_));
        if (!opened.has_value() || !opened.value().allow_broadcast()) {
            return;
        }
        socket_ = std::move(opened).value();
    }
    // A query the system does not take is made up for by the next one.
    static_cast<void>(socket_->send(ask_at_, lan::query()));
}

bool LanGames::read(std::int64_t now) {
    if (!socket_) {
        return false;
    }
    bool changed = false;
    for (int answer = 0; answer < ANSWERS_PER_UPDATE; ++answer) {
        const std::optional<network::Datagram> datagram = socket_->receive();
        if (!datagram) {
            break;
        }
        const auto game = lan::read_game(datagram->bytes);
        if (!game.has_value()) {
            continue;
        }
        const network::Endpoint host{.address = datagram->from.address, .port = game.value().port};
        const auto known = std::ranges::find(games_, host, &Found::host);
        if (!game.value().joinable) {
            // WA's own list shows a game that has started and refuses to
            // join it. This one lists the games to join, and leaves it out.
            if (known != games_.end()) {
                games_.erase(known);
                changed = true;
            }
        } else if (known == games_.end()) {
            games_.push_back({.host = host, .game = game.value(), .seen = now});
            changed = true;
        } else {
            changed = changed || known->game != game.value();
            known->game = game.value();
            known->seen = now;
        }
    }
    return changed;
}

bool LanGames::forget(std::int64_t now) {
    return std::erase_if(games_, [now](const Found& found) { return now - found.seen >= LAN_GAME_KEPT; }) != 0;
}

}  // namespace wh::wormnet
