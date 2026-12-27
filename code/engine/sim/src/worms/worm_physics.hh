// SPDX-License-Identifier: GPL-3.0-or-later
// The worm's own entity handlers: how a worm takes hits,
// lands and bounces. Each runs with a delivery whose self is the worm.
#pragma once

#include <match/handlers.hh>
#include <world/collision.hh>

#include <cstdint>

namespace wh::sim {

inline bool impact_state(WormState state) {
    return (state >= WormState::SLIDING && state <= WormState::TUMBLING) || state == WormState::TUMBLING_NEW;
}

// Another entity ran into the worm.
std::int32_t worm_respond_to_hit(Worm& worm, ObjectId moving, HitSide direction, MatchDelivery& delivery);

// The physics moved the worm into something: it lands, bounces,
// or takes fall damage.
bool worm_confirm_hit(Worm& worm, ObjectId other, HitSide direction, MatchDelivery& delivery);

// Its arc hit something during the settle pass.
void worm_arc_hit(Worm& worm, ObjectId other, MatchDelivery& delivery);

// Pushed, it slides unless it is in a state of its own.
void worm_push(Worm& worm, math::Fixed dx, math::Fixed dy, MatchDelivery& delivery);

// It skimmed off the water.
void worm_skimmed(Worm& worm, MatchDelivery& delivery);

// A flung worm's arc found a gap.
void worm_arc_gap(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
