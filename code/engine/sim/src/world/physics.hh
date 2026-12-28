// SPDX-License-Identifier: GPL-3.0-or-later
// The world's physics pass: after message PRE_PHYSICS, every entity in the world's
// order feels the forces on it, moves along its speed, collides, and
// settles; a resting entity is looked at only every thirteenth frame, except in
// a match that waits between its rounds (wh/sim/state/round_gate.hh).
#pragma once

#include <match/handlers.hh>

#include <cstdint>

namespace wh::sim {

void run_physics(MatchDelivery& delivery);

// Whether the entity moves or is pushed.
[[nodiscard]] bool physically_active(const EntityBlock& block);

// It with: the forces on an entity above the water, the scheme's wind
// field's among them (world/wind_field.hh).
void apply_forces(MatchState& match, ObjectId id, EntityBase& entity);

// The scheme's default air drag and wind push, for an entity whose forces
// are still at their defaults.
void fill_default_forces(MatchState& match, EntityBase& entity, ObjectId self);

}  // namespace wh::sim
