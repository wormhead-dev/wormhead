// SPDX-License-Identifier: GPL-3.0-or-later
// Mines: placed at the start or laid by a worm. A mine
// arms, waits for an entity of its target layers to come within reach,
// counts its fuse down and explodes, unless it turns out a dud.
#pragma once

#include <match/handlers.hh>
#include <world/collision.hh>

#include <cstdint>

namespace wh::sim {

// A mine under `owner` (the projectiles' listener) from its
// weapon's words and its launch. `settle` drops it to the ground below its
// place and tilts it with the slope; `never_dud` is a laid mine's. It takes
// a handle and a place among the match's mines, and the oldest mine gives
// its place up when they are full: it is destroyed there, its own sound
// stopped as it goes. Nothing hears the match's setup, which builds its
// mines with the state alone.
ObjectId construct_mine(MatchDelivery& delivery, ObjectId owner, const MineSettings& settings, const MineLaunch& launch,
                        bool settle, bool never_dud);
ObjectId construct_mine(MatchState& match, ObjectId owner, const MineSettings& settings, const MineLaunch& launch,
                        bool settle, bool never_dud);

// When it goes: it leaves its place among the match's mines, its handle
// goes back, and it leaves the match.
void destroy_mine(MatchDelivery& delivery, ObjectId self);

// When something runs into it: a mine counting down its arming takes the scheme's friction
// again (from logic version 61), then trades momentum as any entity.
std::int32_t mine_respond_to_hit(Mine& mine, ObjectId moving, HitSide direction, MatchDelivery& delivery);

// When it runs into something: it clinks, a fifth as loud as its speed, unless the wind
// shakes things or it is still; it collides as any entity; a dud that a hit
// has set off goes off at its next frame.
bool mine_confirm_hit(Mine& mine, ObjectId other, HitSide direction, MatchDelivery& delivery);

// When it is pushed: the push adds to its speed, after the same friction.
void mine_push(Mine& mine, math::Fixed dx, math::Fixed dy, const MatchState& match);

}  // namespace wh::sim
