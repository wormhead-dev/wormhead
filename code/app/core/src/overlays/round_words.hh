// SPDX-License-Identifier: GPL-3.0-or-later
// What the app says of a simultaneous online round: the line the match draws
// under its board, and the notices that go on a toast.
#pragma once

#include <overlays/toast.hh>
#include <screens/simultaneous_round_loop.hh>

#include <wh/protocol/session/round_messages.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace wh::app {

// Where a simultaneous online round is for this machine: its player's turn is
// being recorded, with what is left of it in milliseconds while a clock runs,
// or it waits for the other players.
struct RoundStatus {
    std::optional<std::uint64_t> remaining_ms;
    bool waiting = false;
    bool recording = false;
};

// What the match says of `status` in WORMHEAD's line under its board: the
// recording, with its whole seconds left rounded up, or "Waiting for the
// others". Empty for neither. Each fits the line's 32 characters
// (game::Match::show_wormhead_phase).
[[nodiscard]] std::string wormhead_phase(const RoundStatus& status);

// A peer fault paired with that peer's display name (empty falls back to the
// 1-based player slot label).
struct RoundFaultNotice {
    std::uint8_t peer = 0;
    std::string name;
    protocol::session::RoundPeerFault fault = protocol::session::RoundPeerFault::INVALID_REVEAL;
};

// How a notice names the player of slot `peer`: `name`, or the slot's number for
// a player without one.
[[nodiscard]] std::string player_label(std::uint8_t peer, const std::string& name);

// Formats one or more simultaneous-round peer faults into a player-facing toast.
[[nodiscard]] Toast::Words round_fault_toast(std::span<const RoundFaultNotice> faults);

// Tells the player that the matches of the players `names` have parted from this
// machine's.
[[nodiscard]] Toast::Words parted_toast(std::span<const std::string> names);

// Tells the player that the others don't see their turn, or not all of it, or
// that it ended before its time.
[[nodiscard]] Toast::Words lost_turn_toast(const LostTurn& lost);

}  // namespace wh::app
