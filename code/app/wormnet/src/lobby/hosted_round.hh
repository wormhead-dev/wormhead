// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <lobby/round_link.hh>

#include <wh/network/tcp_stream.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/wormnet/lobby/lobby_round.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace wh::wormnet {

// The rounds a hosted lobby plays, as WA.exe's host plays them: once the host
// starts, timer 3 looks every 100 ms whether every player's connection has sent
// what it holds, 600 times at most, and what the players send meanwhile is the
// round's. Then the round goes to the match on a link per player, whose bytes
// the round carries until it is played and the lobby takes the connections
// back.
class HostedRound {
public:
    // Each slot's player's connection, as the lobby holds them.
    using Connections = std::array<std::optional<network::TcpStream>, protocol::lobby::HOST_SLOTS>;

    // START: the match's first round, which starts with `seed`.
    void start(std::uint32_t seed);
    // The end screen's start: the next round, with the seed the last one
    // left (rolling_seed()), after the match's `rounds_before` rounds.
    void start_next(std::int32_t rounds_before);

    [[nodiscard]] std::uint32_t rolling_seed() const { return rolling_seed_; }

    // While timer 3 looks, what came on `slot`'s connection is the round's.
    void came_early(std::size_t slot, std::span<const std::uint8_t> bytes);
    // Timer 3, once the host started: the round goes once every connection
    // has sent what it holds, or at the 600th look. `from_wormnet` for a game
    // listed on WormNET.
    void look(protocol::lobby::Host& host, const Connections& players, bool from_wormnet, std::int64_t now);

    // The round handed over, until it is played; none otherwise.
    [[nodiscard]] const LobbyRound* round() const { return round_ ? &round_.value() : nullptr; }

    // A frame of the round: each player's bytes, both ways. The slots whose
    // connections broke now.
    [[nodiscard]] std::vector<std::size_t> carry(Connections& players);

    // The round is played and its session gone: each player still here gets
    // what the session sent last, and the lobby takes its connection back.
    // The next round starts with `rolling_seed`.
    void played(protocol::lobby::Host& host, Connections& players, std::uint32_t rolling_seed);

    // The host leaves: the round and its links go.
    void reset();

private:
    // A player of the round, by its slot, and the round's link on its
    // connection, on the heap where the round's session finds it.
    struct Peer {
        std::size_t slot = 0;
        std::unique_ptr<RoundLink> link;
    };

    void begin_looks();
    void hand_over(protocol::lobby::Host& host, const Connections& players, bool from_wormnet);

    // The seed the round started with, and the one the last round left.
    std::uint32_t seed_ = 0;
    std::uint32_t rolling_seed_ = 0;
    bool next_round_ = false;
    // The match's rounds played before the one handed over.
    std::int32_t rounds_before_ = 0;
    // Timer 3's looks, and when the next is due: none until the first look.
    int looks_ = 0;
    std::optional<std::int64_t> next_look_;
    std::array<std::vector<std::uint8_t>, protocol::lobby::HOST_SLOTS> early_{};
    std::vector<Peer> peers_;
    std::optional<LobbyRound> round_;
};

}  // namespace wh::wormnet
