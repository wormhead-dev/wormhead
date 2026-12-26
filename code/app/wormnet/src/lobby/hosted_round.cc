// SPDX-License-Identifier: GPL-3.0-or-later
#include <lobby/hosted_round.hh>

#include <lobby/round_choices.hh>

#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/session/session.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace wh::wormnet {

namespace {

namespace lobby = protocol::lobby;

// Timer 3 looks every 100 ms, 600 times at most: a minute.
constexpr std::int64_t LOOK_INTERVAL = 100;
constexpr int MOST_LOOKS = 600;

}  // namespace

void HostedRound::start(std::uint32_t seed) {
    seed_ = seed;
    next_round_ = false;
    rounds_before_ = 0;
    begin_looks();
}

void HostedRound::start_next(std::int32_t rounds_before) {
    seed_ = rolling_seed_;
    next_round_ = true;
    rounds_before_ = rounds_before;
    begin_looks();
}

void HostedRound::came_early(std::size_t slot, std::span<const std::uint8_t> bytes) {
    std::vector<std::uint8_t>& early = early_.at(slot);
    early.insert(early.end(), bytes.begin(), bytes.end());
}

// A full send buffer, which keeps the looks going to the last, isn't made on
// a test's loopback connection: the 600th look is left to read.
void HostedRound::look(lobby::Host& host, const Connections& players, bool from_wormnet, std::int64_t now) {
    if (round_) {
        return;
    }

    if (!next_look_) {
        next_look_ = now + LOOK_INTERVAL;
    }

    if (now < *next_look_) {
        return;
    }

    next_look_ = now + LOOK_INTERVAL;
    ++looks_;
    const bool sent = std::ranges::all_of(
        players, [](const std::optional<network::TcpStream>& player) { return !player || player->unsent() == 0; });
    if (sent || looks_ >= MOST_LOOKS) {
        hand_over(host, players, from_wormnet);
    }
}

std::vector<std::size_t> HostedRound::carry(Connections& players) {
    std::vector<std::size_t> broke;
    for (Peer& peer : peers_) {
        std::optional<network::TcpStream>& player = players.at(peer.slot);
        if (!player) {
            continue;
        }

        if (peer.link->closes_transport()) {
            player->abort();
            continue;
        }

        if (peer.link->carry(*player, player->update())) {
            broke.push_back(peer.slot);
        }
    }

    return broke;
}

void HostedRound::played(lobby::Host& host, Connections& players, std::uint32_t rolling_seed) {
    round_.reset();
    for (Peer& peer : peers_) {
        if (std::optional<network::TcpStream>& player = players.at(peer.slot)) {
            host.take_back(peer.slot, peer.link->take_back(*player));
        }
    }

    peers_.clear();
    rolling_seed_ = rolling_seed;
}

void HostedRound::reset() {
    round_.reset();
    peers_.clear();
    begin_looks();
}

void HostedRound::begin_looks() {
    looks_ = 0;
    next_look_.reset();
    early_ = {};
}

// The round's players in the order the game gives the session its connections:
// each present row's from row 1. A player whose connection went while timer 3
// looked plays on a link already lost.
void HostedRound::hand_over(lobby::Host& host, const Connections& players, bool from_wormnet) {
    std::vector<protocol::session::Link*> links;
    const auto& rows = host.rows();
    for (std::size_t row = 1; row < rows.size(); ++row) {
        if (rows.at(row)[lobby::row::PRESENT] == 0) {
            continue;
        }

        for (std::size_t slot = 0; slot < players.size(); ++slot) {
            if (host.row_of(slot) != static_cast<std::int32_t>(row)) {
                continue;
            }

            auto link = std::make_unique<RoundLink>(host.hand_over(slot));
            link->push(early_.at(slot));
            if (!players.at(slot)) {
                link->lose();
            }

            links.push_back(&link->link());
            peers_.push_back({.slot = slot, .link = std::move(link)});
        }
    }

    early_ = {};
    round_ = LobbyRound{
        .choices = hosted_choices(host, lobby::row_text(rows.front(), lobby::row::NICK), seed_, from_wormnet),
        .links = std::move(links),
        .next_round = next_round_,
        .rounds_before = rounds_before_};
}

}  // namespace wh::wormnet
