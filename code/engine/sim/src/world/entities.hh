// SPDX-License-Identifier: GPL-3.0-or-later
// The entities of a match: the objects with a place in the world.
// Their common data is the entity base; what differs by kind is how each
// kind answers the physics (the landscape, the worm and the base each have
// their own). Each answer here is a set of overloads by kind: a kind with its
// own body overloads it, every other entity takes the base entity's.
#pragma once

#include <match/handlers.hh>
#include <world/collision.hh>

#include <concepts>
#include <cstdint>
#include <optional>
#include <type_traits>

namespace wh::sim {

template <typename T>
concept Entity = requires(T& object) {
    { object.entity } -> std::same_as<EntityBase&>;
};

// The entity part of an object, or null when the object is not an entity.
[[nodiscard]] EntityBase* entity_of(MatchState& match, ObjectId id);
[[nodiscard]] const EntityBase* entity_of(const MatchState& match, ObjectId id);

// The object's class tag, or none when there is no such object.
[[nodiscard]] std::optional<KindTag> kind_tag_of(const MatchState& match, ObjectId id);

// Whether an object is a worm (kind tag 18; several physics rules single
// worms out by that tag).
[[nodiscard]] bool is_worm(const MatchState& match, ObjectId id);

// The team whose entity it is, 1-based, or 0 (the base returns
// 0).
[[nodiscard]] std::int32_t owner_team(const MatchState& match, ObjectId id);

// Slot 7: `receiver` is hit by `moving` coming from `direction`; whether it
// took the hit (the base trades momentum).
std::int32_t respond_to_hit(MatchDelivery& delivery, ObjectId receiver, ObjectId moving, HitSide direction);

// The physics moved `self` into `other`; whether the hit counts
// against the two the physics allows a step (the base bounces).
bool confirm_hit(MatchDelivery& delivery, ObjectId self, ObjectId other, HitSide direction);

// Slot 9: `self`'s arc ran into `other` during the settle pass (the base
// reflects its speed).
void arc_hit(MatchDelivery& delivery, ObjectId self, ObjectId other);

// Adds to the speed.
void push(MatchDelivery& delivery, ObjectId self, math::Fixed dx, math::Fixed dy);

// It started or stopped floating (the base only moves the
// camera).
void floating_changed(MatchDelivery& delivery, ObjectId self);

// It bounced off the water (it queues a sound).
void skimmed(MatchDelivery& delivery, ObjectId self);

// The arc's collision pre-check found a gap.
void arc_gap(MatchDelivery& delivery, ObjectId self);

// Adds an impulse divided by the mass, unless the entity holds
// impulses back; whether it was applied.
bool impulse(MatchDelivery& delivery, ObjectId self, std::int32_t dx, std::int32_t dy, std::int32_t spin);

// A new entity's block, in the world's list
// `layer` with the collision shape `shape`; it waits above the map, 1024
// pixels up, until it is placed. The other fields start as the constructor
// sets them.
[[nodiscard]] EntityBlock new_entity_block(const MatchState& match, Layer layer, std::uint32_t shape);

// The rest of the base constructor: the collision cache forgets its entity,
// and the new entity joins the end of the world's list and of its layer's.
void join_world(MatchState& match, ObjectId id, Layer to);

// The entity leaves the world's lists, the collision
// cache forgets it, and it leaves the tree with what it owns. Nothing
// hears it: the match's setup, and the tests.
void destroy_entity(MatchState& match, ObjectId self);
// The same as the match runs: its own sound stops as it
// goes, whatever the kind's own destructor stopped before.
void destroy_entity(MatchDelivery& delivery, ObjectId self);

// The base bodies the kinds fall back on (world/responses.cc).
std::int32_t base_respond_to_hit(MatchDelivery& delivery, EntityBase& receiver, ObjectId moving, HitSide direction);
bool base_confirm_hit(MatchDelivery& delivery, EntityBase& entity, ObjectId other, HitSide direction);
void base_arc_hit(MatchState& match, EntityBase& self, ObjectId other);
bool base_impulse(MatchState& match, EntityBase& self, std::int32_t dx, std::int32_t dy, std::int32_t spin);

}  // namespace wh::sim
