// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/entities.hh>

#include <objects/mine.hh>
#include <objects/strike_worm.hh>
#include <objects/timed_charge.hh>
#include <weapons/arrow.hh>
#include <weapons/projectile.hh>
#include <world/entity_sound.hh>
#include <worms/worm_physics.hh>

#include <wh/math/wrapping.hh>

#include <optional>
#include <type_traits>
#include <variant>

namespace wh::sim {

namespace {

// The entity base, const when T is.
template <typename T>
using EntityPart = std::conditional_t<std::is_const_v<T>, const EntityBase, EntityBase>;

// The entity part of an object, as const as the object; null when the object
// is not an entity.
template <typename Object>
EntityPart<Object>* entity_part(Object& object) {
    if constexpr (Entity<std::remove_const_t<Object>>) {
        return &object.entity;
    } else {
        return nullptr;
    }
}

// entity_of, for a match either const or not.
template <typename State>
EntityPart<State>* entity_in(State& match, ObjectId id) {
    auto* const node = match.objects.find(id);
    if (node == nullptr) {
        return nullptr;
    }

    return std::visit([](auto& object) { return entity_part(object); }, node->kind);
}

}  // namespace

EntityBase* entity_of(MatchState& match, ObjectId id) { return entity_in(match, id); }

const EntityBase* entity_of(const MatchState& match, ObjectId id) { return entity_in(match, id); }

std::optional<KindTag> kind_tag_of(const MatchState& match, ObjectId id) {
    const auto* const node = match.objects.find(id);
    if (node == nullptr) {
        return std::nullopt;
    }

    return std::visit([](const auto& object) { return std::remove_cvref_t<decltype(object)>::KIND_TAG; }, node->kind);
}

bool is_worm(const MatchState& match, ObjectId id) {
    const auto* const node = match.objects.find(id);
    return node != nullptr && std::holds_alternative<Worm>(node->kind);
}

std::int32_t owner_team(const MatchState& match, ObjectId id) {
    const auto* const node = match.objects.find(id);
    if (node == nullptr) {
        return 0;
    }

    if (const auto* worm = std::get_if<Worm>(&node->kind)) {
        return static_cast<std::int32_t>(worm->block.team);
    }

    if (const auto* projectile = std::get_if<Projectile>(&node->kind)) {
        return projectile->block.launch.team;
    }

    if (const auto* mine = std::get_if<Mine>(&node->kind)) {
        return mine->block.launch.team;
    }

    if (const auto* drum = std::get_if<OilDrum>(&node->kind)) {
        return drum->block.set_off_by;
    }

    if (const auto* crate = std::get_if<Crate>(&node->kind)) {
        return crate->block.blown_up_by;
    }

    if (const auto* arrow = std::get_if<Arrow>(&node->kind)) {
        return arrow->block.launch.team;
    }

    if (const auto* charge = std::get_if<TimedCharge>(&node->kind)) {
        return charge->block.launch.team;
    }

    if (const auto* strike_worm = std::get_if<StrikeWorm>(&node->kind)) {
        return strike_worm->block.team;  // The worm's
    }

    return 0;
}

std::int32_t respond_to_hit(MatchDelivery& delivery, ObjectId receiver, ObjectId moving, HitSide direction) {
    std::int32_t result = 0;
    delivery.call(receiver, [&](auto& object, MatchDelivery& own) {
        using Object = std::remove_cvref_t<decltype(object)>;

        if constexpr (std::same_as<Object, Worm>) {
            result = worm_respond_to_hit(object, moving, direction, own);
        } else if constexpr (std::same_as<Object, Mine>) {
            result = mine_respond_to_hit(object, moving, direction, own);
        } else if constexpr (std::same_as<Object, StrikeWorm>) {
            result = strike_worm_respond_to_hit(object, moving, direction, own);
        } else if constexpr (std::same_as<Object, LandscapeEntity> || std::same_as<Object, Crate> ||
                             std::same_as<Object, OilDrum>) {
            result = 0;
        } else if constexpr (Entity<Object>) {
            result = base_respond_to_hit(own, object.entity, moving, direction);
        }
    });
    return result;
}

namespace {

// A gravestone, a crate and an oil drum, when something runs into them, knock
// a fifth as loud as their speed, except while an earthquake shakes the map,
// then are the base entity's.
void knock(const EntityBlock& entity, ids::EffectSample sound, MatchDelivery& delivery) {
    if (delivery.context().data.random.quake_shake != 0) {
        return;
    }

    const std::int32_t speed =
        math::wrapping_add(math::wrapping_abs(entity.speed_y.raw()), math::wrapping_abs(entity.speed_x.raw()));
    restart_own_sound(delivery, entity, sound, speed / 5);
}

}  // namespace

bool confirm_hit(MatchDelivery& delivery, ObjectId self, ObjectId other, HitSide direction) {
    bool result = true;
    delivery.call(self, [&](auto& object, MatchDelivery& own) {
        using Object = std::remove_cvref_t<decltype(object)>;

        if constexpr (std::same_as<Object, Gravestone>) {
            knock(object.entity.block, ids::EffectSample::CROSS_IMPACT, own);
        } else if constexpr (std::same_as<Object, Crate>) {
            knock(object.entity.block, ids::EffectSample::CRATE_IMPACT, own);
        } else if constexpr (std::same_as<Object, OilDrum>) {
            knock(object.entity.block, ids::EffectSample::OIL_DRUM_IMPACT, own);
        }

        if constexpr (std::same_as<Object, Worm>) {
            result = worm_confirm_hit(object, other, direction, own);
        } else if constexpr (std::same_as<Object, Projectile>) {
            result = projectile_confirm_hit(object, other, direction, own);
        } else if constexpr (std::same_as<Object, Mine>) {
            result = mine_confirm_hit(object, other, direction, own);
        } else if constexpr (std::same_as<Object, Arrow>) {
            result = arrow_confirm_hit(object, other, own);
        } else if constexpr (std::same_as<Object, TimedCharge>) {
            result = timed_charge_confirm_hit(object, other, direction, own);
        } else if constexpr (std::same_as<Object, StrikeWorm>) {
            result = strike_worm_confirm_hit(object, other, direction, own);
        } else if constexpr (Entity<Object>) {
            result = base_confirm_hit(own, object.entity, other, direction);
        }
    });
    return result;
}

void arc_hit(MatchDelivery& delivery, ObjectId self, ObjectId other) {
    delivery.call(self, [&](auto& object, MatchDelivery& own) {
        using Object = std::remove_cvref_t<decltype(object)>;

        if constexpr (std::same_as<Object, Worm>) {
            worm_arc_hit(object, other, own);
        } else if constexpr (Entity<Object>) {
            base_arc_hit(own.context(), object.entity, other);
        }
    });
}

void push(MatchDelivery& delivery, ObjectId self, math::Fixed dx, math::Fixed dy) {
    delivery.call(self, [&](auto& object, MatchDelivery& own) {
        using Object = std::remove_cvref_t<decltype(object)>;

        if constexpr (std::same_as<Object, Worm>) {
            worm_push(object, dx, dy, own);
        } else if constexpr (std::same_as<Object, Mine>) {
            mine_push(object, dx, dy, own.context());
        } else if constexpr (Entity<Object>) {
            object.entity.block.speed_x += dx;
            object.entity.block.speed_y += dy;
        }
    });
}

void floating_changed(MatchDelivery& delivery, ObjectId self) {
    delivery.call(self, [](auto& object, MatchDelivery& own) {
        using Object = std::remove_cvref_t<decltype(object)>;

        if constexpr (std::same_as<Object, Projectile>) {
            // The base's splash, unless the last change asked for none.
            if (object.block.skip_splash_camera == 0) {
                splash_sound(own, object.entity.block);
            }

            projectile_floating_changed(object);
        } else if constexpr (std::same_as<Object, Arrow>) {
            arrow_splash(object, own);
        } else if constexpr (Entity<Object>) {
            splash_sound(own, object.entity.block);
        }
    });
}

void skimmed(MatchDelivery& delivery, ObjectId self) {
    delivery.call(self, [&](auto& object, MatchDelivery& own) {
        using Object = std::remove_cvref_t<decltype(object)>;

        if constexpr (Entity<Object>) {
            skim_sound(own, object.entity.block);  // And first in the worm's
        }

        if constexpr (std::same_as<Object, Worm>) {
            worm_skimmed(object, own);
        } else if constexpr (std::same_as<Object, StrikeWorm>) {
            strike_worm_skimmed(object, own);
        }
    });
}

void arc_gap(MatchDelivery& delivery, ObjectId self) {
    delivery.call(self, [&](auto& object, MatchDelivery& own) {
        using Object = std::remove_cvref_t<decltype(object)>;

        if constexpr (std::same_as<Object, Worm>) {
            worm_arc_gap(object, own);
        } else if constexpr (Entity<Object>) {
            // The entity leaves the arc physics.
            object.entity.arc.clear();
            object.entity.block.projectile_physics = 0;
        }
    });
}

bool impulse(MatchDelivery& delivery, ObjectId self, std::int32_t dx, std::int32_t dy, std::int32_t spin) {
    bool applied = false;
    delivery.call(self, [&](auto& object, MatchDelivery& own) {
        if constexpr (Entity<std::remove_cvref_t<decltype(object)>>) {
            applied = base_impulse(own.context(), object.entity, dx, dy, spin);
        }
    });
    return applied;
}

EntityBlock new_entity_block(const MatchState& match, Layer layer, std::uint32_t shape) {
    EntityBlock block{};
    block.layer = layer;
    block.shape = shape;
    block.mass = math::Fixed::from_raw(math::Fixed::ONE_RAW);
    block.roll_factor = 0x100000;
    block.buoyancy = math::Fixed::from_raw(0xCCCC);
    block.speed_scale = math::Fixed::from_raw(math::Fixed::ONE_RAW);
    block.gravity_scale = math::Fixed::from_raw(math::Fixed::ONE_RAW);
    block.unknown_1 = 0x20000;
    block.unknown_2 = 0xF333;
    block.friction = math::Fixed::from_raw(match.settings.entity_friction);
    block.air_resistance = math::Fixed::from_raw(0xFEB8);
    block.restitution = math::Fixed::from_raw(0x9999);
    block.boost_angle = 0x3AE1;
    block.y = math::Fixed::from_int(-1024);
    block.unknown_3 = 0x3333;
    block.unknown_4 = 0x4CCC;
    block.splash_factor = math::Fixed::from_raw(math::Fixed::ONE_RAW);
    block.impulse_scale = math::Fixed::from_raw(math::Fixed::ONE_RAW);
    return block;
}

void join_world(MatchState& match, ObjectId id, Layer to) {
    const auto layer = std::to_underlying(to);
    match.transient.collision_cache.entity = NO_OBJECT;
    match.world.entities.append(id);

    if (layer < match.world.layers.size()) {
        match.world.layers[layer].append(id);
    }
}

void destroy_entity(MatchState& match, ObjectId self) {
    match.transient.collision_cache.entity = NO_OBJECT;

    if (const EntityBase* const entity = entity_of(match, self)) {
        const auto layer = std::to_underlying(entity->block.layer);
        if (layer < match.world.layers.size()) {
            match.world.layers[layer].empty_slot(self);
        }

        match.world.entities.empty_slot(self);
    }

    match.objects.remove(self);
}

void destroy_entity(MatchDelivery& delivery, ObjectId self) {
    delivery.emit(SoundStopped{.slot = {.owner = self, .field = ENTITY_SOUND_FIELD}});
    destroy_entity(delivery.context(), self);
}

}  // namespace wh::sim
