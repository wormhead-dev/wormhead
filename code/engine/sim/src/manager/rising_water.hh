// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's rising water (WormheadRisingWaterRule): the water rises between
// turns on the scheme's schedule, on top of the original game's own rises:
// sudden death's and the Nuclear Test's. A match without the rule has none of
// this, and its water rises as the original's does.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/messages/water_rise.hh>

namespace wh::sim {

// What comes between two turns: the water rises when the schedule has a rise
// due, once after a turn at most. Returns whether it does.
bool raise_scheduled_water(const Manager& manager, MatchDelivery& delivery);

// `rise` as the match takes it. In the original game it takes the place of a
// rise that still goes on, whose rest is lost. With the scheme's rising water
// the two go on as one, since the Immediate turn end doesn't wait for the
// water: in the time the longer of them has left, in whole seconds, and up to
// the map's top.
[[nodiscard]] WaterRise rise_taken(const MatchState& match, const ManagerFrameBlock& frame, const WaterRise& rise);

}  // namespace wh::sim
