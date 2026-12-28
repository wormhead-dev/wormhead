// SPDX-License-Identifier: GPL-3.0-or-later
// A timed charge (the timed charge's handler): it spins five seconds, then
// burns five, giving off a gas cloud each time its phase wraps while above
// water, and explodes where it is; it bubbles and sinks in the water, and
// goes below the map's bottom.
#include <objects/timed_charge.hh>

#include <manager/turn.hh>
#include <match/bubbles.hh>
#include <match/camera.hh>
#include <match/handles.hh>
#include <match/object_random.hh>
#include <match/registry.hh>
#include <objects/gas_cloud.hh>
#include <turn/attack_binding.hh>
#include <turn/immediate_shots.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/explosions.hh>
#include <world/physics.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/payload.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_sub;

// Its world list and collision shape (an object's construction's
// arguments).
constexpr Layer CHARGE_LAYER = Layer::TIMED_CHARGES;
constexpr std::uint32_t CHARGE_SHAPE = 2;
// What it collides with once placed: the landscape, the standing worms, the
// crates, layer 12, the oil drums and the water; the swinging worms under
// the control rules from 2, the jumping ones from 8.
constexpr std::uint32_t CHARGE_LAYERS = 0x421806;
// Each countdown's start.
constexpr std::int32_t COUNTDOWN_MS = 5000;
// Its sprite turns a fiftieth of a turn a frame.
constexpr std::int32_t TURN_STEP = 1310;
// Its gas phase's step a frame, and how far above it a cloud starts.
constexpr std::int32_t GAS_STEP = 59637;
constexpr std::int32_t GAS_RISE = 10;
constexpr std::int32_t BUBBLE_STEP = 0x4000;
constexpr std::int32_t WHOLE_PHASE = Fixed::ONE_RAW;
// Its explosion's push.
constexpr std::int32_t BLAST_PUSH_PERCENT = 100;
// The priority of the splash it queues as it starts to float, and the clink's
// sound.
constexpr std::int32_t SPLASH_PRIORITY = 5;
constexpr std::int32_t PHYSICS_FRAMES = 12;

std::uint32_t placed_layers(const MatchState& match) {
    const std::uint8_t rules = match.setup.control_rules;
    return CHARGE_LAYERS | (rules >= 8 ? 0x10U : 0U) | (rules >= 2 ? 0x20U : 0U);
}

// When it goes: its handle goes back and it leaves the match.
void destroy_charge(MatchDelivery& delivery, ObjectId self) {
    MatchState& match = delivery.context();
    release_handle(match, match.objects.get<TimedCharge>(self).block.handle_slot);
    destroy_entity(delivery, self);
}

// Then it explodes where it is and goes.
void blow_up(TimedCharge& charge, MatchDelivery& delivery) {
    const EntityBlock& entity = charge.entity.block;
    const ImmediateShotScope source(delivery.context(), delivery.self());
    const AttackBinding binding(delivery.context(), static_cast<std::uint32_t>(charge.block.launch.worm));
    explode(delivery, entity.x, entity.y, BLAST_PUSH_PERCENT, charge.block.settings.blast_strength, 0,
            charge.block.launch.team);
    hold_physics(delivery.context(), PHYSICS_FRAMES);
    destroy_charge(delivery, delivery.self());
}

// A gas cloud 10 pixels above it, under the projectiles' launcher,
// each time its phase passes 1.0.
void give_off_gas(TimedCharge& charge, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    TimedChargeBlock& block = charge.block;
    block.gas_phase = wrapping_add(block.gas_phase, GAS_STEP);

    if (block.gas_phase < WHOLE_PHASE) {
        return;
    }

    const Fixed x = charge.entity.block.x;
    const Fixed y = charge.entity.block.y;
    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);

    do {
        if (owner == NO_OBJECT) {
            match.unported.note("a timed charge's gas without its launcher");
        } else {
            construct_gas_cloud(match, owner, x, y - Fixed::from_int(GAS_RISE), block.settings.gas_strength,
                                block.launch.team);
        }

        block.gas_phase -= WHOLE_PHASE;
    } while (block.gas_phase >= WHOLE_PHASE);
}

// Message FRAME.
void frame(TimedCharge& charge, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    TimedChargeBlock& block = charge.block;
    block.turn = wrapping_add(block.turn, TURN_STEP);
    receive_as_entity(charge.entity, message, delivery);
    EntityBlock& entity = charge.entity.block;
    const Fixed x = entity.x;
    const Fixed y = entity.y;
    const Fixed speed_y = entity.speed_y;

    if (block.spin_ms != 0) {
        block.spin_ms = std::max(wrapping_sub(block.spin_ms, FRAME_MS), 0);
    } else {
        record_focus(match, x, y, FocusReason::WEAPON);
        block.fuse_ms = wrapping_sub(block.fuse_ms, FRAME_MS);

        if (block.fuse_ms <= 0) {
            blow_up(charge, delivery);
            return;
        }
    }

    if (physically_active(entity) || block.spin_ms != 0) {
        touch_handle(match, block.handle_slot);
        record_focus(match, x, y, entity.drowned != 0 ? FocusReason::SUNK_WEAPON : FocusReason::WEAPON);
        hold_physics(match, PHYSICS_FRAMES);
    }

    if (entity.drowned != 0) {
        block.bubble_phase = wrapping_add(block.bubble_phase, BUBBLE_STEP);

        while (block.bubble_phase >= WHOLE_PHASE) {
            block.bubble_phase -= WHOLE_PHASE;
            release_bubble(delivery, {.x = x, .y = y, .sizing = BubbleSizing::HIGH_QUARTER});
        }

        if (block.sunk == 0) {
            entity.collides_with = layer_bit(Layer::WATER);
            block.sunk = 1;
        }
    }

    // Afloat it splashes once if it fell in faster than a pixel a
    // frame.
    if (block.floating == 0 && entity.halve_impulse != 0) {
        block.floating = 1;

        if (speed_y.raw() > Fixed::ONE_RAW) {
            queue_sound_at(delivery, entity, ids::EffectSample::SPLASH, SPLASH_PRIORITY);
        }
    }

    if (y.whole() >= match.data.frame.lowest_spawn_y) {
        destroy_charge(delivery, delivery.self());
        return;
    }

    if (block.floating != 0 && entity.halve_impulse == 0) {
        block.floating = 0;
    }

    if (block.sunk == 0 && block.spin_ms == 0) {
        give_off_gas(charge, delivery);
    }

    hold_physics(match, PHYSICS_FRAMES);
}

// Message EXPLOSION: sunk, it takes no explosion. Otherwise it clears the
// explosion's word 5 in the sender's buffer, so neither it nor the objects
// after it report the hit, takes the push as any entity, and loses its
// speed across.
void hit_by_explosion(TimedCharge& charge, const Message& message, MatchDelivery& delivery) {
    if (charge.block.sunk != 0) {
        return;
    }

    constexpr std::size_t REPORTS_WORD = offsetof(Explosion, reports) / sizeof(std::int32_t);

    if (message.shared.size() > REPORTS_WORD) {
        message.shared[REPORTS_WORD] = 0;
    }

    auto blast = decode<Explosion>(message);
    blast.reports = 0;
    const Payload words = encode(blast);
    receive_as_entity(charge.entity,
                      Message{.id = message.id, .sender = message.sender, .payload = words, .size = message.size},
                      delivery);
    charge.entity.block.speed_x = {};
}

// Message PUSH: as message EXPLOSION, without the payload's word 5.
void hit_by_push(TimedCharge& charge, const Message& message, MatchDelivery& delivery) {
    if (charge.block.sunk != 0) {
        return;
    }

    receive_as_entity(charge.entity, message, delivery);
    charge.entity.block.speed_x = {};
}

}  // namespace

ObjectId construct_timed_charge(MatchState& match, const TimedChargeSettings& settings, const LaunchParams& launch) {
    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    if (owner == NO_OBJECT) {
        match.unported.note("a timed charge without its launcher");
        return NO_OBJECT;
    }

    TimedCharge charge{};
    charge.entity.block = new_entity_block(match, CHARGE_LAYER, CHARGE_SHAPE);
    const ObjectId id = add_object(match, owner, std::move(charge));
    keep_immediate_shot_object(match, id);
    join_world(match, id, CHARGE_LAYER);
    TimedCharge& placed = match.objects.get<TimedCharge>(id);
    TimedChargeBlock& block = placed.block;
    block.launch = launch;
    block.settings = settings;
    block.floating = 0;
    block.handle_slot = take_handle(match);
    touch_handle(match, block.handle_slot);
    block.spin_ms = COUNTDOWN_MS;
    block.fuse_ms = COUNTDOWN_MS;
    block.fuse_total_ms = COUNTDOWN_MS;
    // Placed by the landscape alone, then colliding with its layers.
    placed.entity.block.collides_with = layer_bit(Layer::LANDSCAPE);
    move_to(match, id, launch.x, launch.y);
    EntityBlock& entity = match.objects.get<TimedCharge>(id).entity.block;
    entity.speed_x = launch.speed_x;
    entity.speed_y = launch.speed_y;
    entity.collides_with = placed_layers(match);
    entity.bounce_x = Fixed::from_raw(0x9999);
    entity.bounce_y = Fixed::from_raw(0x9999);
    // Its buoyancy, by where it starts: ((x + y) / 256 & 0xFFFF) / 20 + 0.8.
    const std::int32_t start = wrapping_add(launch.x.raw(), launch.y.raw()) / 256;
    entity.buoyancy = Fixed::from_raw(static_cast<std::int32_t>(static_cast<std::uint16_t>(start)) / 20 + 0xCCCC);
    entity.friction = {};
    entity.mass = Fixed::from_raw(Fixed::ONE_RAW);
    entity.steps_past_walls = 0;
    entity.targetable = 1;
    hold_physics(match, PHYSICS_FRAMES);
    return id;
}

bool timed_charge_confirm_hit(TimedCharge& charge, ObjectId other, HitSide direction, MatchDelivery& delivery) {
    const EntityBlock& entity = charge.entity.block;
    const std::int32_t speed = wrapping_add(wrapping_abs(entity.speed_x.raw()), wrapping_abs(entity.speed_y.raw()));
    restart_own_sound(delivery, entity, ids::EffectSample::MINE_IMPACT, speed / 5);
    return base_confirm_hit(delivery, charge.entity, other, direction);
}

void receive(TimedCharge& charge, const Message& message, MatchDelivery& delivery) {
    switch (message.id) {
    case MessageId::FRAME:
        frame(charge, message, delivery);
        return;
    case MessageId::RENDER:
        // Its sprite, turning while it spins and by the fuse burnt after, is
        // drawing.
        return;
    case MessageId::EXPLOSION:
        hit_by_explosion(charge, message, delivery);
        return;
    case MessageId::PUSH:
        hit_by_push(charge, message, delivery);
        return;
    default:
        receive_as_entity(charge.entity, message, delivery);
        return;
    }
}

}  // namespace wh::sim
