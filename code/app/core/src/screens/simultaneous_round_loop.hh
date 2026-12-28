// SPDX-License-Identifier: GPL-3.0-or-later
// Drives a simultaneous online match's per-round commit-reveal lifecycle around
// Match::advance(): starts RecordingStage as a round takes commits (or submits
// an empty commit for a player with nothing to play), submits the recording
// once the match says it is done, and discards one the round went on without.
// No clock is kept here: the private match ends its own turn, and the host's
// exchange decides how long the others are waited for.
#pragma once

#include <wh/game/match/match.hh>
#include <wh/protocol/session/round_exchange.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::app {

// Why the others don't see the player's turn, or not all of it, or why it ended
// before its time.
enum class TurnLoss : std::uint8_t {
    LEFT_OUT,   // this machine was not heard for too long
    CUT_SHORT,  // the recording was too large to send
    NOT_SENT,   // the recording could not be made or sent
    MINIMISED,  // the others waited long enough for a minimised window
    TIME_OVER,  // the round's longest time ran out on a slow machine
};

struct LostTurn {
    TurnLoss loss = TurnLoss::LEFT_OUT;
    std::uint32_t seconds_sent = 0;  // of a turn cut short

    friend bool operator==(const LostTurn&, const LostTurn&) = default;
};

class SimultaneousRoundLoop {
public:
    // Prepares a newly entered COMMITTING round before Match::advance() so the
    // first frame's input is captured in RecordingStage (or submits an empty
    // commit right away).
    void before_advance(game::Match& match);

    // Finishes and submits RecordingStage once it is done
    // (Match::recording_done), or discards it if the round already left
    // COMMITTING.
    void after_advance(game::Match& match);

    // True while waiting on other peers' commits or reveals before play-out.
    [[nodiscard]] bool waiting_for_others() const { return waiting_; }

    // Returns peer faults reported for the most recently started play-out
    // round at most once per round; empty before the first play-out, when a
    // round has no faults, or on repeated calls for the same round.
    [[nodiscard]] std::vector<protocol::session::RoundFault> take_new_round_faults(const game::Match& match);

    // What became of the player's turn when the others don't see all of it or it
    // ended before its time, once for each such turn.
    [[nodiscard]] std::optional<LostTurn> take_lost_turn(const game::Match& match);

    // The peers whose match has parted from this machine's (Match::parted_peers),
    // once in a match: from then on it differs in every round.
    [[nodiscard]] std::vector<std::uint8_t> take_parted_peers(const game::Match& match);

private:
    void clear();
    void reset_for_round(const game::Match& match);
    void submit_empty(game::Match& match);
    void submit_recorded(game::Match& match);
    void lose_turn(game::Match& match);
    void refresh_waiting(const game::Match& match);

    std::optional<std::uint32_t> active_round_;
    std::optional<std::uint32_t> announced_fault_round_;
    std::optional<std::uint32_t> announced_left_out_round_;
    std::optional<LostTurn> lost_turn_;
    bool submitted_ = false;
    bool discarded_ = false;
    bool failed_submit_ = false;
    bool waiting_ = false;
    bool parted_announced_ = false;
};

}  // namespace wh::app
