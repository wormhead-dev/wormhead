// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/physics.hh>

#include <match/draws.hh>
#include <teams/team_effects.hh>
#include <teams/team_records.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/line.hh>
#include <world/wind_field.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/state/round_gate.hh>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <optional>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;

// Set while an entity floats on the water.
constexpr std::uint32_t FLOATS_LAYER_BIT = layer_bit(Layer::WATER);

// While an earthquake shakes the map a resting entity gets a random push of
// the shake's size, unless it is a team's and that team phases through the active team's
// worms. Without an active team, or for an entity no team owns (a
// crate, a gravestone), nothing is asked.
void nudge(MatchDelivery& delivery, ObjectId id, EntityBase& entity) {
    MatchState& match = delivery.context();

    if (entity.block.drowned != 0) {
        return;
    }

    const auto active_team = static_cast<std::uint32_t>(match.data.random.active_team);
    if (active_team != 0) {
        const std::int32_t owner = owner_team(match, id);
        if (owner != 0) {
            const bool allied =
                alliance_of(match, active_team) == alliance_of(match, static_cast<std::uint32_t>(owner));
            const Phasing phasing = allied ? match.settings.friendly_phasing : match.settings.enemy_phasing;
            if (phasing >= Phasing::DAMAGE) {
                return;
            }
        }
    }

    const std::int32_t shake = match.data.random.quake_shake;
    const auto draw = [&] {
        const std::uint32_t value = draw_match_random(match);
        const std::int32_t offset = static_cast<std::int32_t>(static_cast<std::uint16_t>(value >> 8)) - 0x8000;
        return static_cast<std::int32_t>((static_cast<std::int64_t>(shake) * offset) >> 16);
    };
    const std::int32_t dx = draw();
    const std::int32_t dy = draw();
    if (dx != 0 || dy != 0) {
        push(delivery, id, Fixed::from_raw(dx), Fixed::from_raw(dy));
    }
}

// Below the water line an entity that floats is slowed and lifted, unless
// (when it did not float last tick) it is fast and flat enough to skim off
// the surface.
bool float_on_water(MatchDelivery& delivery, ObjectId id, EntityBase& entity, bool was_floating) {
    MatchState& match = delivery.context();
    EntityBlock& block = entity.block;
    if ((block.collides_with & FLOATS_LAYER_BIT) == 0) {
        return false;
    }

    const std::int32_t water_level = match.world.water.water_level;
    if (block.y.whole() <= water_level) {
        return false;
    }

    if (!was_floating) {
        const std::int32_t speed_x = block.speed_x.raw();
        const std::int32_t speed_y = wrapping_abs(block.speed_y.raw());
        const std::int32_t skim = wrapping_abs((block.speed_x * block.splash_factor).raw());
        if (skim > math::wrapping_mul(3, speed_y) && speed_y < 0x80000 && wrapping_abs(speed_x) > 0x60000) {
            const Fixed surface = Fixed::from_int(water_level);
            if (find_collision_at(match, id, block.x, surface) == NO_OBJECT) {
                block.speed_x = block.speed_x * Fixed::from_raw(0xCCCC);
                block.y = surface;
                block.speed_y = -block.speed_y;
                skimmed(delivery, id);
                return false;
            }
        }
    }

    block.speed_x = block.buoyancy * block.speed_x;
    block.speed_y = block.buoyancy * block.speed_y + Fixed::from_raw(19660);
    block.drowned = 1;
    return true;
}

// Gravity pulls, unless the entity rests on something, and the wind pushes
// unless something is beside it; then the speed is scaled. The wind
// field's plain pull stands in for the world's gravity.
void gravity_and_wind(MatchState& match, ObjectId id, EntityBase& entity, std::int32_t world_gravity) {
    EntityBlock& block = entity.block;
    const Fixed gravity = Fixed::from_raw(world_gravity) * block.gravity_scale;
    if (gravity.raw() == 0) {
        return;
    }

    const bool moving = block.speed_x.raw() != 0 || block.speed_y.raw() != 0 || block.resting < 0;
    if (!moving) {
        const Fixed below = block.y + Fixed::from_raw(gravity.raw() > 0 ? Fixed::ONE_RAW : -Fixed::ONE_RAW);
        if (find_collision_at(match, id, block.x, below) != NO_OBJECT) {
            return;
        }
    }

    block.speed_y += gravity;
    const Fixed wind = Fixed::from_raw(match.world.water.wind) * block.wind_scale;
    const Fixed beside = block.x + Fixed::from_raw(wind.raw() > 0 ? Fixed::ONE_RAW : -Fixed::ONE_RAW);
    if (find_collision_at(match, id, beside, block.y) == NO_OBJECT) {
        block.speed_x += wind;
    }

    block.speed_x = block.speed_scale * block.speed_x;
    block.speed_y = block.speed_scale * block.speed_y;
    block.accelerated = 1;
}

// An entity on a line feels only gravity, scaled by its own.
void pull_on_line(EntityBlock& block, std::int32_t gravity) {
    const Fixed pull = Fixed::from_raw(gravity) * block.gravity_scale;
    if (pull.raw() != 0) {
        block.speed_y += pull;
        block.accelerated = 1;
    }
}

}  // namespace

void apply_forces(MatchState& match, ObjectId id, EntityBase& entity) {
    EntityBlock& block = entity.block;
    // In emulation bucket 10 an entity on a line feels the field too: with,
    // which pulls it on its line by the gravity it is given.
    const bool mode_10 = match.settings.emulation_bucket == 10;
    if (!mode_10 && block.projectile_physics != 0) {
        pull_on_line(block, felt_gravity(match));
        return;
    }

    fill_default_forces(match, entity, id);
    std::optional<std::int32_t> gravity = felt_gravity(match);

    if (match.settings.wind_delivery != WindDelivery::NONE && match.settings.emulation_bucket != 9) {
        gravity = feel_field(match, id, entity);
    }

    if (!gravity) {
        return;
    }

    if (mode_10 && block.projectile_physics != 0) {
        pull_on_line(block, *gravity);
    } else {
        gravity_and_wind(match, id, entity, *gravity);
    }
}

namespace {

// A rolling entity's spin follows its speed.
void roll(MatchState& match, EntityBlock& block) {
    if (block.roll_factor == 0) {
        return;
    }

    const std::int32_t speed_x = block.speed_x.raw();
    const std::int32_t third_y = wrapping_abs(block.speed_y.raw()) / 3;
    const auto divisor = static_cast<std::int32_t>((static_cast<std::int64_t>(411774) * block.roll_factor) >> 16);
    std::optional<std::int32_t> spin;
    if (third_y <= wrapping_abs(speed_x)) {
        spin = math::fixed_divide(speed_x, divisor);
    } else if (const auto magnitude = math::fixed_divide(third_y, divisor)) {
        spin = speed_x < 0 ? math::wrapping_neg(*magnitude) : *magnitude;
    }

    if (!spin) {
        match.unported.note("a division WA.exe faults on (an entity's roll)");
        return;
    }

    block.spin = *spin;
    block.angle = static_cast<std::uint32_t>(wrapping_add(static_cast<std::int32_t>(block.angle), block.spin));
}

// Whether a resting entity is looked at in this step: every thirteenth, by its
// place in the world's order. Where every player records apart, what the others
// fire changes that place in the play-out, and a worm whose ground is gone would
// fall sooner or later than its player saw, so there each is looked at in every
// step.
bool looked_at(const MatchState& match, std::int32_t order) {
    constexpr std::uint32_t LOOKED_AT_EVERY = 13;
    return rounds_gated(match) || (static_cast<std::uint32_t>(order) + match.data.frame.frame) % LOOKED_AT_EVERY == 0;
}

// One entity's physics for the step.
void settle(MatchDelivery& delivery, ObjectId id, std::int32_t order) {
    MatchState& match = delivery.context();
    // run_physics passes only the entities it found.
    EntityBase* entity = entity_of(match, id);
    assert(entity != nullptr);

    if (entity->block.targetable == 0 || entity->block.settle_hold != 0) {
        return;
    }

    if (entity->block.resting > 0) {
        const bool active = physically_active(entity->block);
        if (!looked_at(match, order) && !active) {
            if (match.data.random.quake_shake != 0) {
                nudge(delivery, id, *entity);
            }

            return;
        }

        entity->block.resting = 0;
    }

    refresh_overlaps(match, id);
    const std::uint32_t floated = entity->block.drowned;
    entity->block.drowned = 0;
    entity->block.active_this_tick = 0;
    entity->block.accelerated = 0;

    if (!float_on_water(delivery, id, *entity, floated != 0)) {
        apply_forces(match, id, *entity);
    }

    entity = entity_of(match, id);

    if (entity->block.drowned != floated) {
        floating_changed(delivery, id);
    }

    if (entity->block.projectile_physics != 0) {
        swing_on_line(delivery, id);
        entity = entity_of(match, id);
    } else {
        std::int32_t time_left = Fixed::ONE_RAW;
        for (std::int32_t hits = 0; time_left != 0 && hits < 2;) {
            const Hit hit = move_along_speed(match, id, time_left);
            const bool counts = hit.other == NO_OBJECT || confirm_hit(delivery, id, hit.other, hit.direction);
            if (counts) {
                ++hits;
            }
        }

        entity = entity_of(match, id);
        roll(match, entity->block);
    }

    EntityBlock& block = entity->block;
    if (match.settings.rules().floater_drowns_at_floor() && (block.collides_with & FLOATS_LAYER_BIT) != 0 &&
        block.drowned == 0 && block.y.whole() >= match.data.frame.lowest_spawn_y) {
        block.drowned = 1;
        block.y = Fixed::from_int(match.data.frame.lowest_spawn_y);
        floating_changed(delivery, id);
    }

    if (const std::int32_t limit = match.settings.max_speed; limit != 0) {
        const auto clamp = [limit](Fixed speed) {
            const std::int32_t raw = speed.raw();
            return Fixed::from_raw(raw < -limit ? -limit : raw > limit ? limit : raw);
        };
        block.speed_x = clamp(block.speed_x);
        block.speed_y = clamp(block.speed_y);
    }

    if (block.speed_x.raw() == 0 && block.speed_y.raw() == 0 &&
        find_collision(match, id, block.x, block.y + Fixed::from_int(1), block.shape, block.collides_with) !=
            NO_OBJECT) {
        block.accelerated = 0;
    }

    if (match.data.random.quake_shake != 0 && block.accelerated == 0) {
        nudge(delivery, id, *entity);
    }

    entity = entity_of(match, id);

    if (!physically_active(entity->block)) {
        entity->block.resting = 1;
    }
}

}  // namespace

bool physically_active(const EntityBlock& block) {
    return block.speed_x.raw() != 0 || block.speed_y.raw() != 0 || block.drowned != 0 || block.active_this_tick != 0 ||
           block.accelerated != 0;
}

void fill_default_forces(MatchState& match, EntityBase& entity, ObjectId self) {
    // A crate, a gravestone and an oil drum keep their own forces.
    constexpr std::array OWN_FORCES{KindTag::CRATE, KindTag::GRAVESTONE, KindTag::OIL_DRUM};
    const std::optional<KindTag> tag = kind_tag_of(match, self);
    if (tag && std::ranges::contains(OWN_FORCES, *tag)) {
        return;
    }

    const bool worm = tag == KindTag::WORM;
    EntityBlock& block = entity.block;
    const Settings& settings = match.settings;
    if (block.speed_scale.raw() == Fixed::ONE_RAW && settings.air_drag != 0 && (settings.air_drag_on_worms || !worm)) {
        block.speed_scale = Fixed::from_raw(static_cast<std::int32_t>(0x10000u - settings.air_drag));
    }

    if (block.wind_scale.raw() == 0 && settings.wind_push != 0 && (settings.wind_push_on_worms || !worm)) {
        block.wind_scale = Fixed::from_raw(static_cast<std::int32_t>(settings.wind_push));
    }
}

void run_physics(MatchDelivery& delivery) {
    MatchState& match = delivery.context();

    // Each entity once, entities added on the way included; by the rules
    // one that changes layer (and so moves to the end of the list) is not
    // moved twice.
    for (const ObjectId id : match.world.entities.slots()) {
        if (EntityBase* const entity = entity_of(match, id)) {
            entity->settled_this_pass = false;
        }
    }

    const bool once = match.settings.rules().physics_moves_each_once();

    for (std::size_t index = 0; index < match.world.entities.size(); ++index) {
        const ObjectId id = match.world.entities[index];
        EntityBase* const entity = entity_of(match, id);
        if (entity == nullptr || entity->settled_this_pass) {
            continue;
        }

        const HandlingScope<MatchState> handled(match, id);
        // The stagger counts from 1 (it moves the cursor first).
        settle(delivery, id, static_cast<std::int32_t>(index + 1));
        // A destroyed entity stays in the tree until the step's sweep.
        EntityBase* const after = entity_of(match, id);
        assert(after != nullptr);
        after->settled_this_pass = once;
    }
}

}  // namespace wh::sim
