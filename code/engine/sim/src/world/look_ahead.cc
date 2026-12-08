// SPDX-License-Identifier: GPL-3.0-or-later
// The draw-time advance (the object's physics for message RENDER, the
// restore).
#include <wh/sim/look_ahead.hh>

#include <world/collision.hh>
#include <world/entities.hh>
#include <world/line.hh>
#include <world/physics.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <variant>

namespace wh::sim {

namespace {

using math::Fixed;

constexpr std::int32_t WHOLE_STEP = Fixed::ONE_RAW;
constexpr std::int32_t MOST_WALKS = 10;
// What the water adds to an entity's fall under it.
constexpr std::int32_t WATER_LIFT = 19660;
// By the rules a thrusting worm takes its speed again only while slower than
// 16 pixels.
constexpr std::int32_t THRUST_SPEED_LIMIT = 0x100000;

// Under the water a floating entity is slowed by its buoyancy and lifted
// (simpler than the frame's own test).
bool sink_in_water(const MatchState& match, EntityBlock& block) {
    if (block.y.whole() <= match.world.water.water_level) {
        return false;
    }

    block.speed_x = block.buoyancy * block.speed_x;
    block.speed_y = block.buoyancy * block.speed_y + Fixed::from_raw(WATER_LIFT);
    return true;
}

// Every kind, when the swing runs into something: the swing ran into `other`. With the newer control
// rules a swinging worm stops it dead; otherwise it bounces back, keeping
// its restitution. Unlike in the frame, nothing else moves.
void bounce_off(const MatchState& match, EntityBlock& block, ObjectId other) {
    // What a swing runs into is always an entity.
    const EntityBase* const hit = entity_of(match, other);
    assert(hit != nullptr);

    if (match.setup.control_rules >= 2 && hit->block.layer == Layer::SWINGING_WORMS) {
        block.speed_x = {};
        block.speed_y = {};
        return;
    }

    block.speed_x = -(block.speed_x * block.restitution);
    block.speed_y = -(block.speed_y * block.restitution);
}

// The worm's, when the swing runs into something: unless it ran into a crate or a list-12 entity, it
// bounces; a thrusting worm takes its new speed again as an impulse, and
// under the rope speed limit loses its thrust.
void worm_bounce_off(MatchState& match, Worm& worm, ObjectId other, bool& thrust_lost) {
    const EntityBase* const hit = entity_of(match, other);
    assert(hit != nullptr);

    if (hit->block.layer == Layer::CRATES || hit->block.layer == Layer::UNKNOWN_12) {
        return;
    }

    EntityBlock& block = worm.entity.block;
    bounce_off(match, block, other);

    if (worm.block.thrusting == 0) {
        return;
    }

    const std::int32_t speed_x = block.speed_x.raw();
    const std::int32_t speed_y = block.speed_y.raw();

    if (!match.settings.rules().thrust_at_any_speed() &&
        math::wrapping_add(math::wrapping_abs(speed_x), math::wrapping_abs(speed_y)) >= THRUST_SPEED_LIMIT) {
        return;
    }

    base_impulse(match, worm.entity, speed_x, speed_y, 0);

    if (match.settings.max_rope_speed != 0) {
        worm.block.thrusting = 0;
        thrust_lost = true;
    }
}

// The swing's hit response, by kind.
void swing_hit(MatchState& match, ObjectId self, ObjectId other, bool& thrust_lost) {
    auto& kind = match.objects.at(self).kind;
    if (auto* const worm = std::get_if<Worm>(&kind)) {
        worm_bounce_off(match, *worm, other, thrust_lost);
    } else {
        bounce_off(match, entity_of(match, self)->block, other);
    }
}

// The game's swing: unless the line lost its hold, air resistance, then up
// to ten walks of the step's part, the entity facing along the line.
void swing(MatchState& match, ObjectId self, std::int32_t part, bool& thrust_lost) {
    EntityBase& entity = *entity_of(match, self);
    LinePlan plan = plan_line(entity);
    if (lost_hold(match, self, entity, plan)) {
        return;
    }

    EntityBlock& block = entity.block;
    block.speed_x = block.speed_x * block.air_resistance;
    block.speed_y = block.speed_y * block.air_resistance;
    std::int32_t time_left = WHOLE_STEP;
    std::int32_t part_left = part;

    for (std::int32_t walk = 1;; ++walk) {
        const ObjectId hit = walk_line(match, self, entity, plan, time_left, &part_left);
        if (hit != NO_OBJECT) {
            swing_hit(match, self, hit, thrust_lost);
        }

        // WA.exe also stops once no part is left, which a walk never leaves.
        if (walk >= MOST_WALKS || time_left == 0) {
            break;
        }

        plan = plan_line(entity);
    }

    std::int32_t heading = 0;

    for (const ArcStep& step : entity.arc) {
        heading = math::wrapping_add(heading, step.angle_change);
    }

    block.angle = static_cast<std::uint32_t>(math::wrapping_add(heading, 0x8000) & 0xFFFF);
}

}  // namespace

std::optional<Ahead> LookAhead::advance(ObjectId id, Fixed part, bool flying) {
    auto* const node = match_.objects.find(id);
    if (node == nullptr || entity_of(match_, id) == nullptr) {
        return std::nullopt;
    }

    const auto saved = node->kind;
    Ahead ahead;
    const std::int32_t step_part = std::clamp(part.raw(), 0, WHOLE_STEP);
    if (step_part != 0) {
        EntityBase& entity = *entity_of(match_, id);
        EntityBlock& block = entity.block;

        if (flying) {
            block.collides_with = 0;
        }

        block.accelerated = 0;

        if (!flying && ((block.collides_with & layer_bit(Layer::WATER)) == 0 || !sink_in_water(match_, block))) {
            apply_forces(match_, id, entity);
        }

        if (block.projectile_physics != 0) {
            swing(match_, id, step_part, ahead.thrust_lost);
        } else {
            // Up to two moves, the second only after a move that hit
            // nothing yet left time, which a move never does.
            std::int32_t time_left = step_part;
            static_cast<void>(move_along_speed(match_, id, time_left));
        }
    }

    ahead.entity = *entity_of(match_, id);
    // The entity goes back as it was; the collision cache keeps what it
    // learned, as WA.exe's does.
    match_.objects.at(id).kind = saved;
    return ahead;
}

}  // namespace wh::sim
