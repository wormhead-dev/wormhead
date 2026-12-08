// SPDX-License-Identifier: GPL-3.0-or-later
// Strike worms: a strike of drop kind 1 drops them. A worm's
// body that rolls, flies, slides and lands with a worm's sprites and its
// team's voice, takes crates for a worm of its team, and once it rests says
// its last words and explodes. No strike of WA.exe's own tables drops one.
#pragma once

#include <match/handlers.hh>
#include <world/collision.hh>

#include <wh/math/fixed.hh>

#include <cstdint>

namespace wh::sim {

// A strike worm under `owner` (the projectiles'
// launcher) for worm `slot` of `team`, at (x, y) moving `speed_x`
// across. It faces the map's middle, takes a handle and starts rolling.
ObjectId construct_strike_worm(MatchState& match, ObjectId owner, std::int32_t team, std::int32_t slot, math::Fixed x,
                               math::Fixed y, math::Fixed speed_x);

// When something runs into it: a moving worm (or strike worm) pushes it across and it says an
// "ow"; a jumping one more than 8 pixels below it and less than 45 degrees
// off straight below sets it rolling at the jumper's speed down; otherwise,
// while it falls, slides, rolls or flies, it trades momentum as any entity.
std::int32_t strike_worm_respond_to_hit(StrikeWorm& worm, ObjectId moving, HitSide direction, MatchDelivery& delivery);

// When it runs into something: a fall stops on what is below it; a roll or a flight remembers
// its fastest bump, kicks up dust, lands hard on the landscape when falling
// fast enough, and says an "oof" now and then; then it collides as any entity
// and turns to face where it slides.
bool strike_worm_confirm_hit(StrikeWorm& worm, ObjectId other, HitSide direction, MatchDelivery& delivery);

// After the skim's splash: it flies on, and under the scheme's
// replay rule the turn's replay is wanted.
void strike_worm_skimmed(StrikeWorm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
