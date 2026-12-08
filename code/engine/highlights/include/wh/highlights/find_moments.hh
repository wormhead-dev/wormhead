// SPDX-License-Identifier: GPL-3.0-or-later
// wh::highlights::find_moments -- the moments of a played match worth
// watching again, each kind best first:
//
// - shots: each weapon use that hurt or killed enemies, scored by the damage,
//   the kills (drownings and more than one kill score more), how far its
//   projectile flew, a grenade's bounces, and whether it was fired from the
//   rope or in mid-air;
// - turns with two kills or more for the team whose turn it was;
// - rope stunts: the rope runs of some length, or ending in a shot from the
//   rope that hurt or killed, scored by how often the worm took hold, how far
//   and how fast it went, and what that shot did;
// - the busiest stretches: explosions, damage, deaths and things moving at
//   once, the best few that do not overlap and in which something blew up,
//   was hurt or died.
//
// Damage is the turn's: what enemies (other alliances) lose from a shot
// until the match has counted the turn, given to the turn's last shot before
// it. That leaves out what the water takes, poison's toll and sudden
// death's. A kill is the dead worm's killer's, as the match records it, given
// to that worm's last shot before it.
#pragma once

#include <wh/highlights/facts.hh>
#include <wh/highlights/moment.hh>

namespace wh::highlights {

[[nodiscard]] Moments find_moments(const Facts& facts);

}  // namespace wh::highlights
