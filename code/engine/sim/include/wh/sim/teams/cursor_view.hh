// SPDX-License-Identifier: GPL-3.0-or-later
// The girder's cursor kept in view: the limits a team's choice of the Girder
// or the Bridge kit finds (wh::sim::CursorKeptInView), and a cursor moved to
// them. The cursor is the input's (wh/sim/events/cursor.hh); the match only
// tells the limits.
#pragma once

#include <wh/sim/events/cursor.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/team.hh>

#include <optional>

namespace wh::sim {

// The limits of `team`'s cursor now, as reads them: none unless its weapon
// is the Girder or the Bridge kit and the match has the picture of its
// target handle.
[[nodiscard]] std::optional<CursorKeptInView> girder_cursor_limits(const MatchState& match, const Team& team);

// `cursor` moved inside the limits, then, with a reach, pulled a pixel at a
// time toward the worm, across then down, until it is within the reach, and
// held inside the limits once more, each side's push moving the other way
// by as much toward the worm.
[[nodiscard]] CursorPoint kept_in_view(const CursorKeptInView& limits, CursorPoint cursor);

}  // namespace wh::sim
