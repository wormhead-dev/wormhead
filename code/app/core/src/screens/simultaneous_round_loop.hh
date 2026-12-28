// SPDX-License-Identifier: GPL-3.0-or-later
// Drives a simultaneous online match's per-round commit-reveal lifecycle
// around Match::advance(): anchors the round clock on entry to COMMITTING,
// starts RecordingStage (or submits an empty commit for spectators), finishes
// and submits on clock expiry, frame cap or the end of a worm's placement,
// discards stale stages when the round advances past COMMITTING, and closes the
// round on the host once the local commit is in and the deadline expires.
#pragma once

#include <wh/game/match/match.hh>
#include <wh/protocol/session/round_exchange.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::app {

class SimultaneousRoundLoop {
public:
    // Grace window added after the host's own round deadline before calling
    // close_online_round(), covering client start lag and commit round-trip
    // latency. When all peers commit earlier, RoundExchange still auto-closes
    // immediately without waiting.
    static constexpr std::uint64_t HOST_CLOSE_GRACE_MS = 2000;

    // Prepares a newly entered COMMITTING round before Match::advance() so the
    // first frame's input is captured in RecordingStage (or submits an empty
    // spectator commit right away).
    void before_advance(game::Match& match, std::uint64_t now_ms);

    // Finishes and submits RecordingStage on clock expiry, frame cap or the
    // end of a worm's placement, discards RecordingStage if the round already left COMMITTING, and closes
    // COMMITTING on the host once the deadline has passed.
    void after_advance(game::Match& match, std::uint64_t now_ms);

    // Milliseconds left on the active round clock at `now_ms`, or none when no
    // simultaneous recording clock is running.
    [[nodiscard]] std::optional<std::uint64_t> round_remaining_ms(std::uint64_t now_ms) const;

    // True while waiting on other peers' commits or reveals before play-out.
    [[nodiscard]] bool waiting_for_others() const { return waiting_; }

    // Returns peer faults reported for the most recently started play-out
    // round at most once per round; empty before the first play-out, when a
    // round has no faults, or on repeated calls for the same round.
    [[nodiscard]] std::vector<protocol::session::RoundFault> take_new_round_faults(const game::Match& match);

private:
    void clear();
    void reset_for_round(const game::Match& match, std::uint64_t now_ms);
    void submit_empty(game::Match& match);
    void submit_recorded(game::Match& match);
    void refresh_waiting(const game::Match& match);

    std::optional<std::uint32_t> active_round_;
    std::optional<std::uint32_t> announced_fault_round_;
    std::uint64_t round_start_ms_ = 0;
    std::uint64_t round_duration_ms_ = 0;
    bool clock_active_ = false;
    bool submitted_ = false;
    bool discarded_ = false;
    bool failed_submit_ = false;
    bool close_called_ = false;
    bool waiting_ = false;
};

}  // namespace wh::app
