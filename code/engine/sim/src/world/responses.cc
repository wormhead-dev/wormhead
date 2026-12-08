// SPDX-License-Identifier: GPL-3.0-or-later
// The base entity's collision responses: what every
// entity does on a hit unless its kind has its own.

#include <world/collision.hh>
#include <world/entities.hh>
#include <world/physics.hh>
#include <world/wind_field.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_sub;

std::int32_t speed_sum(const EntityBlock& block) {
    return wrapping_add(wrapping_abs(block.speed_x.raw()), wrapping_abs(block.speed_y.raw()));
}

std::int32_t signum(std::int32_t value) { return value < 0 ? -1 : value > 0 ? 1 : 0; }

// The game's 16.16 division, reporting the fault WA.exe would stop on.
std::int32_t fixed_div(MatchState& match, std::int32_t a, std::int32_t b) {
    if (const auto quotient = math::fixed_divide(a, b)) {
        return *quotient;
    }

    match.unported.note("a division WA.exe faults on (an entity's mass)");
    return 0;
}

// Whether a force pushing the way the entity already moves keeps it from
// bouncing along that axis: when the force, with the bounce added,
// outweighs the speed with the bounce taken off.
bool force_holds_against_bounce(std::int32_t speed, std::int32_t bounce, std::int32_t force) {
    if (static_cast<std::uint32_t>(bounce) - 1U > 0xFFFEU) {
        return false;
    }

    if (signum(speed) == 0 || signum(speed) != signum(force)) {
        return false;
    }

    return static_cast<std::int64_t>(wrapping_abs(force)) * (Fixed::ONE_RAW + bounce) >=
           static_cast<std::int64_t>(wrapping_abs(speed)) * (Fixed::ONE_RAW - bounce);
}

// The hit reverses the speed across the surface. Hitting a wall, an entity
// that steps past walls first looks a pixel up, then a pixel down, for a
// free cell to slip into, letting up to two other entities take the hit on
// the way.
void reflect(MatchDelivery& delivery, EntityBase& entity, ObjectId self, ObjectId other, HitSide direction) {
    MatchState& match = delivery.context();
    EntityBlock& block = entity.block;

    switch (direction) {
    case HitSide::UP:
    case HitSide::DOWN:
        block.speed_x = block.speed_x * block.friction;
        block.speed_y = -(block.speed_y * block.bounce_y);
        return;
    case HitSide::RIGHT:
    case HitSide::LEFT:
        if (block.steps_past_walls != 0) {
            Fixed step_y = Fixed::from_raw(-Fixed::ONE_RAW);
            const Fixed step_x = Fixed::from_raw(block.speed_x.raw() >= 0 ? Fixed::ONE_RAW : -Fixed::ONE_RAW);
            std::int32_t taken = 0;
            ObjectId blocker = find_collision_at(match, self, block.x + step_x, block.y - Fixed::from_int(1));
            bool escaped = true;
            while (blocker != NO_OBJECT) {
                if (blocker == other || !match.settings.rules().wall_slip_asks_blockers() ||
                    respond_to_hit(delivery, blocker, self, direction) == 0) {
                    if (step_y.raw() >= 0) {
                        escaped = false;
                        break;
                    }

                    step_y = Fixed::from_int(1);
                    taken = 0;
                } else if ((!is_worm(match, self) || entity_of(match, blocker)->block.layer != Layer::MOVING_WORMS) &&
                           (++taken >= 2)) {
                    return;
                }

                blocker = find_collision_at(match, self, block.x + step_x, block.y + step_y);
            }

            if (escaped) {
                block.x += step_x;
                block.y += step_y;
                block.resting = std::min(block.resting, 0);
                // friction * 30 / 32, the product wrapped first and the
                // division rounding toward 0.
                const std::int32_t damping = math::wrapping_mul(block.friction.raw(), 30) / 32;
                block.speed_x = block.speed_x * Fixed::from_raw(damping);
                return;
            }
        }

        block.speed_x = -(block.speed_x * block.bounce_x);
        block.speed_y = block.speed_y * block.friction;
        return;
    default:
        return;
    }
}

// After the hit, a speed too small to matter stops, on both sides.
void settle_pair(MatchDelivery& delivery, EntityBase& entity, ObjectId self, ObjectId other, HitSide direction) {
    reflect(delivery, entity, self, other, direction);
    MatchState& match = delivery.context();
    const std::int32_t settle_below = match.world.settling.settle_below.raw();
    if (speed_sum(entity.block) < settle_below) {
        entity.block.speed_y = {};
        entity.block.speed_x = {};
    }

    if (EntityBase* const hit = entity_of(match, other); hit != nullptr && speed_sum(hit->block) < settle_below) {
        hit->block.speed_y = {};
        hit->block.speed_x = {};
    }
}

}  // namespace

// `moving` ran into `receiver`; along the axis of the hit the two trade
// half the momentum difference, across it the mover keeps its speed times
// the receiver's friction.
std::int32_t base_respond_to_hit(MatchDelivery& delivery, EntityBase& receiver, ObjectId moving_id, HitSide direction) {
    MatchState& match = delivery.context();
    EntityBase* const moving_entity = entity_of(match, moving_id);
    if (moving_entity == nullptr) {
        return 0;
    }

    EntityBlock& moving = moving_entity->block;
    EntityBlock& block = receiver.block;
    const std::int32_t damp_below = match.world.settling.damp_below.raw();
    std::int32_t impulse_x = 0;
    std::int32_t impulse_y = 0;

    switch (direction) {
    case HitSide::UP:
    case HitSide::DOWN: {
        const std::int32_t moving_momentum = (moving.speed_y * moving.mass).raw();
        const std::int32_t receiver_momentum = (block.speed_y * block.mass).raw();
        moving.speed_x = moving.speed_x * block.friction;

        if (wrapping_abs(moving.speed_x.raw()) < damp_below) {
            moving.speed_x = {};
        }

        if (signum(moving_momentum) == signum(receiver_momentum) &&
            wrapping_abs(moving.speed_y.raw()) <= wrapping_abs(block.speed_y.raw())) {
            return 1;
        }

        impulse_y = wrapping_sub(moving_momentum, receiver_momentum);

        if (wrapping_abs(impulse_y) >= damp_below) {
            impulse_y = (Fixed::from_raw(impulse_y) * Fixed::from_raw(0x8000)).raw();
        }

        break;
    }
    case HitSide::RIGHT:
    case HitSide::LEFT: {
        const std::int32_t moving_momentum = (moving.speed_x * moving.mass).raw();
        const std::int32_t receiver_momentum = (block.speed_x * block.mass).raw();
        moving.speed_y = moving.speed_y * block.friction;

        if (wrapping_abs(moving.speed_y.raw()) < damp_below) {
            moving.speed_y = {};
        }

        if (signum(moving_momentum) == signum(receiver_momentum) &&
            wrapping_abs(moving.speed_x.raw()) <= wrapping_abs(block.speed_x.raw())) {
            return 1;
        }

        impulse_x = wrapping_sub(moving_momentum, receiver_momentum);

        if (wrapping_abs(impulse_x) >= damp_below) {
            impulse_x = (Fixed::from_raw(impulse_x) * Fixed::from_raw(0x8000)).raw();
        }

        break;
    }
    default:
        break;
    }

    // In this order: the receiver may be the mover itself.
    block.speed_x = Fixed::from_raw(wrapping_add(block.speed_x.raw(), fixed_div(match, impulse_x, block.mass.raw())));
    block.speed_y = Fixed::from_raw(wrapping_add(block.speed_y.raw(), fixed_div(match, impulse_y, block.mass.raw())));
    moving.speed_x =
        Fixed::from_raw(wrapping_sub(moving.speed_x.raw(), fixed_div(match, impulse_x, moving.mass.raw())));
    moving.speed_y =
        Fixed::from_raw(wrapping_sub(moving.speed_y.raw(), fixed_div(match, impulse_y, moving.mass.raw())));
    const std::int32_t settle_below = match.world.settling.settle_below.raw();
    if (speed_sum(moving) < settle_below) {
        moving.speed_y = {};
        moving.speed_x = {};
    }

    if (speed_sum(block) < settle_below) {
        block.speed_y = {};
        block.speed_x = {};
    }

    return 1;
}

// The physics moved the entity into `other`. Unless the other takes the
// hit, the entity bounces off it. Under the scheme's bounce or wind field,
// a force pushing the entity on into the surface takes away its bounce
// across it for this hit. WA.exe lends the field its own two argument slots
// for the forces; where it asks the field for none (emulation bucket 9) or
// the field writes none (at the radial field's centre), it weighs what the
// slots still hold: the other entity's address across and the direction
// down.
bool base_confirm_hit(MatchDelivery& delivery, EntityBase& entity, ObjectId other, HitSide direction) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    const auto emulation_bucket = static_cast<std::int32_t>(match.settings.emulation_bucket);

    // In emulation buckets 3 to 9 any entity but a worm or the landscape's (tags 18
    // and 28) leaves the hit to the other, else settles the pair.
    if (static_cast<std::uint32_t>(emulation_bucket - 3) < 7 && !is_worm(match, self) &&
        kind_tag_of(match, self) != KindTag::LANDSCAPE_ENTITY) {
        if (respond_to_hit(delivery, other, self, direction) == 0) {
            settle_pair(delivery, entity, self, other, direction);
        }

        return true;
    }

    const bool outside_modes_10_to_34 = static_cast<std::uint32_t>(emulation_bucket - 10) >= 25;
    if (!outside_modes_10_to_34 && respond_to_hit(delivery, other, self, direction) != 0) {
        return true;
    }

    EntityBlock& block = entity.block;
    const Fixed saved_bounce_x = block.bounce_x;
    const Fixed saved_bounce_y = block.bounce_y;
    fill_default_forces(match, entity, self);
    // Emulation bucket 9 asks the field for no forces.
    std::optional<FieldPull> pull;

    if (emulation_bucket != 9) {
        pull = field_pull(match, block, true);
    }

    const bool weighs_forces = (pull && pull->kind != FieldPullKind::NONE) || match.settings.bounce != 0;
    if (weighs_forces) {
        const bool written = pull && pull->pulled;
        // An address is positive and outweighs any speed, as the largest
        // force does.
        const std::int32_t force_x = written ? pull->x : std::numeric_limits<std::int32_t>::max();
        const std::int32_t force_y = written ? pull->y : std::to_underlying(direction);

        if (direction == HitSide::LEFT || (direction == HitSide::RIGHT && emulation_bucket >= 35)) {
            if (force_x != 0 && force_holds_against_bounce(block.speed_x.raw(), block.bounce_x.raw(), force_x)) {
                block.bounce_x = {};
            }
        } else if (force_y != 0 && force_holds_against_bounce(block.speed_y.raw(), block.bounce_y.raw(), force_y)) {
            block.bounce_y = {};
        }

        if (!outside_modes_10_to_34 || respond_to_hit(delivery, other, self, direction) == 0) {
            settle_pair(delivery, entity, self, other, direction);
        }

        block.bounce_x = saved_bounce_x;
        block.bounce_y = saved_bounce_y;
        // In modes 10..34 a worm's answer is the low byte of its
        // bounce.
        return outside_modes_10_to_34 || !is_worm(match, self) || (saved_bounce_y.raw() & 0xFF) != 0;
    }

    if (!outside_modes_10_to_34 || respond_to_hit(delivery, other, self, direction) == 0) {
        settle_pair(delivery, entity, self, other, direction);
    }

    return true;
}

// The arc ran into `other`. With the newer control rules a hit on a
// layer-5 entity hands it the speed; otherwise the speed reverses,
// keeping the entity's restitution.
void base_arc_hit(MatchState& match, EntityBase& self, ObjectId other) {
    EntityBlock& block = self.block;
    EntityBase* const hit = entity_of(match, other);
    if (match.setup.control_rules >= 2 && hit != nullptr && hit->block.layer == Layer::SWINGING_WORMS) {
        hit->block.speed_x = block.speed_x * block.restitution;
        hit->block.speed_y = block.speed_y * block.restitution;
        block.speed_x = {};
        block.speed_y = {};
        return;
    }

    block.speed_x = -(block.speed_x * block.restitution);
    block.speed_y = -(block.speed_y * block.restitution);
}

bool base_impulse(MatchState& match, EntityBase& self, std::int32_t dx, std::int32_t dy, std::int32_t spin) {
    EntityBlock& block = self.block;
    if (block.settle_hold != 0) {
        return false;
    }

    block.speed_x = Fixed::from_raw(wrapping_add(block.speed_x.raw(), fixed_div(match, dx, block.mass.raw())));
    block.speed_y = Fixed::from_raw(wrapping_add(block.speed_y.raw(), fixed_div(match, dy, block.mass.raw())));
    block.spin = wrapping_add(block.spin, spin);
    return true;
}

}  // namespace wh::sim
