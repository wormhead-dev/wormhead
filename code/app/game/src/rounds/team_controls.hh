// SPDX-License-Identifier: GPL-3.0-or-later
// Every team's controls in a match of rounds, from one round to the next. A
// team's controls remember what the match told them: that its weapon is aimed
// with the cursor and where the cursor is, that its weapon panel is open, that
// a detonation is owed. A round's recording and its play-out both start from
// the controls as the last play-out left them, so both make the same commands
// of the same frames, and what a player chose in one round still holds in the
// next.
#pragma once

#include <wh/controls/commands/recorded_input.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <array>
#include <cstdint>
#include <memory>

namespace wh::game {

class TeamControls {
public:
    // The controls the last play-out left for `team` (1-based); none before
    // the team's first.
    [[nodiscard]] const controls::RecordedInput* of(std::int32_t team) const;

    // What a play-out leaves of `team`'s controls, for the next round: what
    // they know of the match, without the frames they played.
    void keep(std::int32_t team, controls::RecordedInput&& controls);

private:
    // On the heap: a team's controls are several kilobytes.
    std::array<std::unique_ptr<controls::RecordedInput>, sim::SIMULTANEOUS_TEAM_SLOTS> kept_;
};

}  // namespace wh::game
