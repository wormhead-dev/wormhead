// SPDX-License-Identifier: GPL-3.0-or-later
// What a player's private recording and the play-out of every recording have
// in common: the step that opens the round, and the controls that play a
// team's frames. Both start from the match waiting between two turns, open the
// round with the same command and start the controls the same way, from what
// the last play-out left of them (TeamControls), so a team's controls hear the
// same turn start and make the same commands of the same frames.
#pragma once

#include <wh/controls/commands/recorded_input.hh>
#include <wh/sim/command.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <vector>

namespace wh::game {

// The controls that play `log`'s frames for `team` of `match`, as its player
// plays them. They go on from `kept`, the team's controls as the last play-out
// left them, with every key let go. Without, they are new: `panel_line_height`
// is font 15's line height, for their weapon panel, and a team whose turn is on
// already hears it start.
[[nodiscard]] controls::RecordedInput round_controls(const sim::MatchState& match, controls::ActionLog log,
                                                     std::int32_t team, std::int32_t panel_line_height,
                                                     const controls::RecordedInput* kept = nullptr);

// Opens the round a match waits for between two turns (sim::RoundGate). In a
// match without the wait the round is open from the start.
class RoundOpening {
public:
    // `teams`: who plays the turn, team k as bit k - 1.
    RoundOpening(const sim::MatchState& match, std::uint8_t teams);

    [[nodiscard]] bool gated() const { return gated_; }

    // Takes `team` out of the turn: its turn ends as the round opens.
    void leave_out(std::int32_t team);

    // Whether the coming step comes before the round's first: nobody's frames
    // are played yet. Adds the command that opens the round to `commands` when
    // the match first waits for it.
    [[nodiscard]] bool holds(const sim::MatchState& match, std::vector<sim::Command>& commands);

    // Whether the round has opened: its turn is on or past.
    [[nodiscard]] bool opened(const sim::MatchState& match) const;

    // Whether the match waits for the round after this one. That is so too when
    // this round never opened, since the player whose worm it was to place had
    // left: the next one is that worm's successor's.
    [[nodiscard]] bool over(const sim::MatchState& match) const;

private:
    bool gated_ = false;
    bool asked_ = false;
    std::uint8_t teams_ = 0;
};

}  // namespace wh::game
