// SPDX-License-Identifier: GPL-3.0-or-later
// The crate that may fall after a turn, the Crate Shower's and the scheme's
// every 250 frames.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/manager.hh>

#include <cstdint>

namespace wh::sim {

// A crate for `team`, the next team to play: while the map holds fewer
// crates than the scheme's limit, the crate bag draws its kind, the drop
// point finder a place, and for a weapon or a utility the team's weighted
// list the weapon (or, under the scheme's hidden contents, the list itself
// goes in). Now and then, once enough crates have fallen, a super weapon
// falls instead. With `announce` a line is said. Returns whether a crate
// fell. Team 0, no next team, drops nothing.
bool drop_crate(MatchDelivery& delivery, std::int32_t team, bool announce);

// While a Crate Shower lasts in its team's turn: every 4000 ms a crate falls
// on the bottom of a free place clear of the worms, holding a weapon from the
// crate bag (pair 2), or under the scheme's hidden contents a crate of that
// weapon's kind drawn when it is taken or seen. No place ends the shower.
// Below logic version 484 the physics keeps running while it lasts.
void shower_crate(Manager& manager, MatchDelivery& delivery);
void shower_crate(MatchDelivery& delivery, std::int32_t& timer_ms, std::uint32_t& left);

// The scheme's drop every 250 frames (SettingsBlock::periodic_weapon_drops; the
// turn's hand over), at a step's start: unless a crate is moving, crates for
// the next team to play, as after a turn but one or the scheme's count
// (SettingsBlock::drops_after_shot) each time, as its
// SettingsBlock::emulation_bucket and SettingsBlock::early_emulation say.
void drop_periodic_crates(Manager& manager, MatchDelivery& delivery);

}  // namespace wh::sim
