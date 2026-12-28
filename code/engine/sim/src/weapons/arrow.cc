// SPDX-License-Identifier: GPL-3.0-or-later
// A Longbow arrow: it flies, pushes what it hits and sticks in the
// landscape, sinks in the water, and is gone below the map.
#include <weapons/arrow.hh>

#include <effects/effects.hh>
#include <manager/turn.hh>
#include <match/bubbles.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/handles.hh>
#include <match/object_random.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <turn/attack_binding.hh>
#include <turn/immediate_shots.hh>
#include <weapons/weapon_load.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/explosions.hh>
#include <world/girder.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/land_edit.hh>
#include <wh/sim/messages/push.hh>
#include <wh/sim/messages/team_message.hh>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_sub;

// What an arrow adds to the weapons flying.
constexpr std::int32_t ARROW_WEIGHT = 2;
// Its collision shapes: its own while it flies (an object's construction's
// subtype 6, then 7), and one a 32nd of a turn from shape 10 that it tests
// where it points.
constexpr std::uint32_t RESTING_SHAPE = 6;
constexpr std::uint32_t FLYING_SHAPE = 7;
constexpr std::uint32_t FIRST_HEADING_SHAPE = 10;
constexpr std::int32_t PUSH_SHARE = 4;
// Its chips of the landscape: across a 20th of a turn, a 65536th of a pixel
// ahead.
constexpr std::int32_t CHIP_SPREAD = 3276;
constexpr std::int32_t CHIP_REACH = 1;
// Where it starts to fall: 64 pixels past the map's left side or right
// side, or, by the rules and not moving across, 2048 pixels above the map.
constexpr std::int32_t LEFT_OF_MAP = -0x400000;
constexpr std::int32_t PAST_RIGHT = 64;
constexpr std::int32_t ABOVE_MAP = -0x8000000;
constexpr std::int32_t FALLING_GRAVITY = 0x20000;
// Bubbles under the water: one a wrap of the phase.
constexpr std::int32_t BUBBLE_STEP = 0x4000;
constexpr std::int32_t BUBBLE_WRAP = 0x10000;
constexpr std::int32_t HELD_PHYSICS_FRAMES = 12;
// Its sounds' priority: the strike and the splash as it first floats;
// its splash when it goes in or out of the water is at 0.
constexpr std::int32_t ARROW_SOUND_PRIORITY = 5;
constexpr std::int32_t WATER_SOUND_PRIORITY = 0;
// That splash is a twentieth of the entity's.
constexpr std::int32_t QUIETER_SPLASH = 20;

// Every layer but the landscape's and, when `past_gravestones`, the
// gravestones'.
std::uint32_t all_but_landscape(bool past_gravestones) {
    const std::uint32_t landscape = layer_bit(Layer::LANDSCAPE);

    if (!past_gravestones) {
        return ~landscape;
    }

    return ~(landscape | layer_bit(Layer::GRAVESTONES));
}

// It points where it moves, if it moves (the game's 16-bit angle of
// its speed, kept to the low word).
void face_speed(Arrow& arrow) {
    const EntityBlock& entity = arrow.entity.block;
    if (entity.speed_x.raw() != 0 || entity.speed_y.raw() != 0) {
        arrow.block.heading =
            math::atan2(entity.speed_x, Fixed::from_raw(math::wrapping_neg(entity.speed_y.raw()))).units;
    }

    arrow.block.heading &= 0xFFFF;
}

// The 32nd of a turn it points in.
std::size_t heading_sector(const Arrow& arrow) { return static_cast<std::size_t>(arrow.block.heading >> 11); }

std::uint32_t heading_shape(const Arrow& arrow) {
    return FIRST_HEADING_SHAPE + static_cast<std::uint32_t>(heading_sector(arrow));
}

// It takes `shape` unless that shape would collide where it is.
bool try_shape(MatchState& match, ObjectId self, Arrow& arrow, std::uint32_t shape) {
    EntityBlock& entity = arrow.entity.block;
    if (find_collision(match, self, entity.x, entity.y, shape, entity.collides_with) != NO_OBJECT) {
        return false;
    }

    entity.shape = shape;
    return true;
}

// It struck `hit`. Chips fly and it thuds; the landscape keeps it,
// anything else takes a quarter of its speed and its damage, turned back
// when it is the arrow's own archer.
void strike(Arrow& arrow, ObjectId hit, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const EntityBlock& entity = arrow.entity.block;
    ArrowBlock& block = arrow.block;
    ObjectId archer = NO_OBJECT;
    if (block.launch.team != 0 && block.launch.worm != 0) {
        archer = find_worm(match.objects, block.launch.team, block.launch.worm);
    }

    throw_chips(delivery, entity.x, entity.y,
                math::atan2(entity.speed_x, Fixed::from_raw(math::wrapping_neg(entity.speed_y.raw()))).units,
                CHIP_SPREAD, CHIP_REACH);
    queue_sound_at(delivery, entity, ids::EffectSample::LONGBOW_IMPACT, ARROW_SOUND_PRIORITY);
    const EntityBase* const other = entity_of(match, hit);
    if (other == nullptr) {
        match.unported.note("an arrow striking an archer who is gone");
        return;
    }

    if (other->block.layer == Layer::LANDSCAPE) {
        block.sticking = 1;
        return;
    }

    Push push{.kind = PushKind::ARROW,
              .x = entity.x,
              .y = entity.y,
              .dx = entity.speed_x.raw() / PUSH_SHARE,
              .dy = entity.speed_y.raw() / PUSH_SHARE,
              .damage = block.damage,
              .team = block.launch.team};

    if (hit == archer) {
        push.dx = math::wrapping_neg(push.dx);
        push.dy = math::wrapping_neg(push.dy);
    }

    const ImmediateShotScope source(delivery.context(), delivery.self());
    const AttackBinding binding(match, static_cast<std::uint32_t>(block.launch.worm));
    send_to(delivery, hit, push);
}

// When it goes: its weight leaves the load, the manager hears its team's
// arrow is gone, its handle goes back, and it leaves the match.
void destroy_arrow(Arrow& arrow, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    match.transient.weapon_load = wrapping_sub(match.transient.weapon_load, ARROW_WEIGHT);

    if (arrow.block.launch.team != 0) {
        send_manager(delivery, ProjectileGone{.team = arrow.block.launch.team});
    }

    release_handle(match, arrow.block.handle_slot);
    destroy_entity(delivery, delivery.self());
}

// Having struck the landscape, it takes its resting shape and looks where it
// points for anything but the landscape; anything there takes its push,
// otherwise its picture lands there as landscape.
void stick(Arrow& arrow, MatchDelivery& delivery) {
    if (arrow.block.sticking == 0) {
        return;
    }

    MatchState& match = delivery.context();
    try_shape(match, delivery.self(), arrow, RESTING_SHAPE);
    face_speed(arrow);
    const EntityBlock& entity = arrow.entity.block;
    const ObjectId hit = probe_shape(match, heading_shape(arrow), entity.x, entity.y,
                                     all_but_landscape(match.settings.rules().sticking_arrow_passes_gravestones()));
    if (hit != NO_OBJECT) {
        strike(arrow, hit, delivery);
    } else if (const auto& picture = match.setup.arrow_images[heading_sector(arrow)]) {
        land_image(match, *picture, entity.x.whole(), entity.y.whole());
        delivery.emit(LandImaged{.kind = LandImageKind::ARROW,
                                 .index = static_cast<std::int32_t>(heading_sector(arrow)),
                                 .x = entity.x.whole(),
                                 .y = entity.y.whole()});
    } else {
        match.unported.note("an aim-arrow picture the game data did not give");
    }

    arrow.block.sticking = 0;
}

// Where it points, it hits anything but the landscape, or else the
// landscape; then it strikes and sticks, and it is done (false). Nothing
// hit, it takes its flying shape, if that fits.
bool fly(Arrow& arrow, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    face_speed(arrow);
    const EntityBlock& entity = arrow.entity.block;
    const std::uint32_t shape = heading_shape(arrow);
    ObjectId hit = find_collision(match, self, entity.x, entity.y, shape,
                                  all_but_landscape(match.settings.rules().arrow_passes_gravestones()));
    if (hit == NO_OBJECT) {
        hit = find_collision(match, self, entity.x, entity.y, shape, layer_bit(Layer::LANDSCAPE));
    }

    if (hit == NO_OBJECT) {
        return try_shape(match, self, arrow, FLYING_SHAPE);
    }

    strike(arrow, hit, delivery);
    stick(arrow, delivery);
    return false;
}

// Where it starts, the landscape strikes the archer (the arrow is shot
// inside the ground); anything else there is struck itself. False when it
// is done at once.
bool start(Arrow& arrow, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    face_speed(arrow);
    const EntityBlock& entity = arrow.entity.block;
    const std::uint32_t shape = heading_shape(arrow);
    if (probe_shape(match, shape, entity.x, entity.y, layer_bit(Layer::LANDSCAPE)) != NO_OBJECT) {
        strike(arrow, find_worm(match.objects, arrow.block.launch.team, arrow.block.launch.worm), delivery);
        return false;
    }

    if (const ObjectId hit =
            find_collision(match, self, entity.x, entity.y, shape,
                           all_but_landscape(match.settings.rules().starting_arrow_passes_gravestones()));
        hit != NO_OBJECT) {
        strike(arrow, hit, delivery);
        return false;
    }

    return try_shape(match, self, arrow, FLYING_SHAPE);
}

// The object's construction after the base constructor.
void construct(Arrow& arrow, std::int32_t damage, const LaunchParams& launch, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    match.transient.weapon_load = wrapping_add(match.transient.weapon_load, ARROW_WEIGHT);

    if (launch.team != 0) {
        send_manager(delivery, ProjectileLaunched{.team = launch.team});
    }

    ArrowBlock& block = arrow.block;
    block.handle_slot = take_handle(match);
    block.launch = launch;
    block.damage = damage;
    EntityBlock& entity = arrow.entity.block;
    entity.collides_with = 0;
    entity.mass = Fixed::from_raw(Fixed::ONE_RAW);
    entity.speed_x = launch.speed_x;
    entity.speed_y = launch.speed_y;
    entity.bounce_x = {};
    entity.bounce_y = {};
    entity.wind_scale = {};
    entity.gravity_scale = {};
    entity.steps_past_walls = 0;
    entity.targetable = 1;
    // Placed with nothing to collide with, then colliding with all but the
    // gravestones.
    move_to(match, delivery.self(), launch.x, launch.y);
    entity.collides_with = match.settings.rules().arrow_passes_gravestones() ? ~layer_bit(Layer::GRAVESTONES) : ~0U;

    if (!start(arrow, delivery)) {
        destroy_arrow(arrow, delivery);
    }
}

// Message FRAME.
void frame(Arrow& arrow, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    receive_as_entity(arrow.entity, message, delivery);
    EntityBlock& entity = arrow.entity.block;
    ArrowBlock& block = arrow.block;
    const std::int32_t x = entity.x.raw();
    const std::int32_t y = entity.y.raw();
    const std::int32_t speed_y = entity.speed_y.raw();
    if (block.falling == 0) {
        const auto right_of_map = static_cast<std::int32_t>(
            static_cast<std::uint32_t>(wrapping_add(match.setup.map_width, PAST_RIGHT)) << 16);
        if (x < LEFT_OF_MAP || x > right_of_map ||
            (match.settings.rules().arrow_falls_from_above() && entity.speed_x.raw() == 0 && y < ABOVE_MAP)) {
            entity.gravity_scale = Fixed::from_raw(FALLING_GRAVITY);
            block.falling = 1;
        }
    }

    // Its state change: far enough from the map's middle, it is done at the end
    // of its frame.
    if (math::wrapping_abs(wrapping_sub(x >> 16, match.setup.map_width / 2)) >= match.setup.side_limit) {
        entity.state = 1;
    }

    if ((y >> 16) >= match.data.frame.lowest_spawn_y) {
        hold_physics(match, HELD_PHYSICS_FRAMES);
        destroy_arrow(arrow, delivery);
        return;
    }

    if (entity.drowned != 0 || entity.halve_impulse != 0 || (y >> 16) >= match.data.frame.water_level) {
        block.bubble_phase = wrapping_add(block.bubble_phase, BUBBLE_STEP);

        while (block.bubble_phase >= BUBBLE_WRAP) {
            release_bubble(delivery,
                           {.x = Fixed::from_raw(x), .y = Fixed::from_raw(y), .sizing = BubbleSizing::HIGH_THIRD});
            block.bubble_phase -= BUBBLE_WRAP;
        }
    }

    // Floating: a splash on its first frame afloat, coming down at more than
    // a pixel a frame.
    if (entity.halve_impulse != 0) {
        if (block.was_floating == 0 && math::wrapping_abs(speed_y) > Fixed::ONE_RAW) {
            queue_sound_at(delivery, entity, ids::EffectSample::SPLASH, ARROW_SOUND_PRIORITY);
        }

        block.was_floating = 1;
    } else {
        block.was_floating = 0;
    }

    if (entity.drowned != 0 && block.sunk == 0) {
        entity.collides_with = layer_bit(Layer::WATER);
        block.sunk = 1;
    }

    hold_physics(match, HELD_PHYSICS_FRAMES);
    record_weapon_focus(match, Fixed::from_raw(x), Fixed::from_raw(y), entity.drowned != 0);
    if (block.sunk != 0 || fly(arrow, delivery)) {
        if (entity.state == 0) {
            return;
        }

        stick(arrow, delivery);
    }

    hold_physics(match, HELD_PHYSICS_FRAMES);
    destroy_arrow(arrow, delivery);
}

}  // namespace

void shoot_arrow(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch) {
    MatchState& match = delivery.context();
    if (overloads(match, ARROW_WEIGHT)) {
        // Too much in flight: by the rules the match also shows a message
        // (its text is drawing).
        if (!match.settings.rules().overload_shows_no_message()) {
            match.data.random.game_state = GameState::FAULT;
        }

        return;
    }

    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    if (owner == NO_OBJECT) {
        match.unported.note("an arrow without its launcher");
        return;
    }

    Arrow arrow{};
    arrow.entity.block = new_entity_block(match, Layer::ARROWS, RESTING_SHAPE);
    const ObjectId id = add_object(match, owner, std::move(arrow));
    keep_immediate_shot_object(match, id);
    join_world(match, id, Layer::ARROWS);
    delivery.call(id, [&](auto& object, MatchDelivery& own) {
        if constexpr (std::same_as<std::remove_cvref_t<decltype(object)>, Arrow>) {
            construct(object, weapon.parameter, launch, own);
        }
    });
}

void arrow_splash(const Arrow& arrow, MatchDelivery& delivery) {
    const EntityBlock& entity = arrow.entity.block;
    queue_sound_at(delivery, entity, ids::EffectSample::SPLASH, WATER_SOUND_PRIORITY,
                   splash_volume(entity) / QUIETER_SPLASH);
}

bool arrow_confirm_hit(Arrow& arrow, ObjectId other, MatchDelivery& delivery) {
    strike(arrow, other, delivery);
    // Its state change: it is done at the end of its frame.
    arrow.entity.block.state = 1;
    arrow.entity.block.settle_hold = 1;
    return true;
}

void receive(Arrow& arrow, const Message& message, MatchDelivery& delivery) {
    // Only the frame reaches it; the render is drawing, and it takes no
    // other message at all.
    if (message.id == MessageId::FRAME) {
        frame(arrow, message, delivery);
    }
}

}  // namespace wh::sim
