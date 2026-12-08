// SPDX-License-Identifier: GPL-3.0-or-later
// Where a new worm starts.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/setup/setup_stop.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/roster_worm.hh>
#include <wh/sim/state/settings_block.hh>

#include <cstdint>
#include <expected>

namespace wh::sim {

struct WormPlacement {
    math::Fixed x;
    math::Fixed y;
    // The worm waits above the map for its player to place it.
    bool by_hand = false;
};

// Where worm `worm` of team `team` (1-based) starts: where its roster record
// says, if it says; with the worms placed by hand (MatchSetup::
// worm_placement BY_HAND), half way across the map 10000 pixels up;
// otherwise on a spawn key, which leaves the list: the first or the last in
// the list when the scheme takes them in order (by the team's alliance), or
// one drawn by weight with the placement generator. When no key is
// left (or the draw finds none) the landscape is searched with the same
// generator (the worm's respawn pick, from the worm's construction). The worm
// being built is already in WA.exe's world then, at its base construction's
// place (0, -1024), where it neither stands in the search's picture nor
// rules out any place, so it is placed before it joins. The setup stops only
// where WA.exe faults (a map of no width).
[[nodiscard]] std::expected<WormPlacement, setup::SetupStop> place_worm(MatchState& match,
                                                                        const SettingsBlock& settings,
                                                                        std::int32_t team, const RosterWorm& worm);

}  // namespace wh::sim
