// SPDX-License-Identifier: GPL-3.0-or-later
// An oil drum: it falls and sinks, goes below the map's bottom, and
// explodes into fire at the frame after something set it off.
#include <objects/oil_drum.hh>

#include <manager/turn.hh>
#include <match/bubbles.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/handles.hh>
#include <match/object_random.hh>
#include <objects/fire.hh>
#include <turn/attack_binding.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/explosions.hh>
#include <world/physics.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/push.hh>

#include <algorithm>
#include <cstdint>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;

// Its collision shape (an object's construction's subtype).
constexpr std::uint32_t DRUM_SHAPE = 9;
// What it collides with once placed: the landscape, the standing, moving
// and jumping worms, the crates, the projectiles' layer 12 and the water;
// the swinging worms under the control rules from 2, the floating ones from
// 8.
constexpr std::uint32_t DRUM_LAYERS = 0x40180E;
// The close-combat damage that sets it off.
constexpr std::int32_t PUSH_DAMAGE_LIMIT = 50;
// Its explosion.
constexpr std::int32_t BLAST_PUSH_PERCENT = 100;
constexpr std::int32_t BLAST_STRENGTH = 50;
// Its fires.
constexpr std::int32_t DRUM_FIRE_MS = 5000;
constexpr std::int32_t DRUM_FIRE_GENERATIONS = 15;

// When it goes: its handle goes back, and it leaves the match.
void destroy_drum(OilDrum& drum, MatchDelivery& delivery) {
    release_handle(delivery.context(), drum.block.handle_slot);
    destroy_entity(delivery, delivery.self());
}

// It goes off at its next frame.
void set_off(OilDrum& drum, std::int32_t team) {
    drum.entity.block.state = 1;
    drum.block.set_off_by = team;
}

// Message FRAME.
void frame(OilDrum& drum, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    receive_as_entity(drum.entity, message, delivery);
    const EntityBlock& entity = drum.entity.block;
    OilDrumBlock& block = drum.block;
    if (entity.drowned != 0) {
        block.sunk = 1;
    }

    if (physically_active(entity)) {
        touch_handle(match, block.handle_slot);
        record_focus(match, entity.x, entity.y, FocusReason::MOVING_OBJECT);
        hold_physics(match, 12);
    }

    if (entity.drowned != 0) {
        block.bubble_phase += 0x4000;

        while (block.bubble_phase >= Fixed::ONE_RAW) {
            block.bubble_phase -= Fixed::ONE_RAW;
            release_bubble(delivery, {.x = entity.x, .y = entity.y, .sizing = BubbleSizing::HIGH_QUARTER});
        }

        // WA.exe would let it collide with the water alone here, but it has
        // set `sunk` just before.
    }

    if (entity.y.whole() < match.data.frame.lowest_spawn_y) {
        if (entity.state == 0) {
            return;
        }

        // It explodes, and four fires fly from it with a whoosh; the
        // camera looks (drawing).
        const AttackBinding binding(match, 0, true);
        explode(delivery, entity.x, entity.y, BLAST_PUSH_PERCENT, BLAST_STRENGTH, 0, block.set_off_by);
        throw_fires_to_corners(match, entity.x, entity.y, DRUM_FIRE_MS, DRUM_FIRE_GENERATIONS, block.set_off_by);
        constexpr std::int32_t WHOOSH_PRIORITY = 5;
        queue_sound_at(delivery, entity, ids::EffectSample::PETROL, WHOOSH_PRIORITY);
    }

    destroy_drum(drum, delivery);
}

// Message EXPLOSION: unless it sank, it takes the push without reporting it
// (before logic version 78 clearing the payload's word 5 for the objects
// after it too); any push sets it off, for the explosion's team, which by
// the rules a match of full phasing forgets.
void hit_by_explosion(OilDrum& drum, const Message& message, MatchDelivery& delivery) {
    if (drum.block.sunk != 0) {
        return;
    }

    MatchState& match = delivery.context();
    auto blast = decode<Explosion>(message);
    clear_reports_for_the_rest(message, match);
    const std::int32_t team = blast.team;
    blast.reports = 0;
    const Payload words = encode(blast);
    receive_as_entity(drum.entity,
                      Message{.id = message.id, .sender = message.sender, .payload = words, .size = message.size},
                      delivery);
    const std::int32_t hit = std::exchange(drum.entity.block.impulse_total, 0);
    if (hit == 0) {
        return;
    }

    set_off(drum, team);

    if (!match.settings.rules().drum_keeps_setter() && match.settings.friendly_phasing >= Phasing::DAMAGE &&
        match.settings.enemy_phasing >= Phasing::DAMAGE) {
        drum.block.set_off_by = 0;
    }
}

// Message PUSH: unless it sank, a strike of kind 1 adds its damage and sets
// it off at 50; any other sets it off at once.
void hit_by_push(OilDrum& drum, const Message& message) {
    if (drum.block.sunk != 0) {
        return;
    }

    const Push push = decode<Push>(message);
    if (push.kind == PushKind::FIRE) {
        drum.block.push_damage = math::wrapping_add(drum.block.push_damage, push.damage);

        if (drum.block.push_damage >= drum.block.push_damage_limit) {
            set_off(drum, push.team);
        }

        return;
    }

    set_off(drum, push.team);
}

}  // namespace

ObjectId construct_oil_drum(MatchState& match, ObjectId owner, Fixed x, Fixed y, bool settle) {
    OilDrum drum{};
    drum.entity.block = new_entity_block(match, Layer::OIL_DRUMS, DRUM_SHAPE);
    drum.block.push_damage_limit = PUSH_DAMAGE_LIMIT;
    const ObjectId id = add_object(match, owner, std::move(drum));
    join_world(match, id, Layer::OIL_DRUMS);
    OilDrum& placed = match.objects.get<OilDrum>(id);
    placed.block.handle_slot = take_handle(match);
    touch_handle(match, placed.block.handle_slot);
    // Placed by the landscape alone, then colliding with its layers.
    placed.entity.block.collides_with = layer_bit(Layer::LANDSCAPE);
    move_to(match, id, x, y);
    EntityBlock& entity = match.objects.get<OilDrum>(id).entity.block;
    const std::uint8_t rules = match.setup.control_rules;
    entity.collides_with = DRUM_LAYERS | (rules >= 8 ? 0x10U : 0U) | (rules >= 2 ? 0x20U : 0U);
    entity.bounce_x = {};
    entity.bounce_y = Fixed::from_raw(0x8000);
    entity.wind_scale = {};
    entity.mass = Fixed::from_raw(Fixed::ONE_RAW);
    entity.targetable = 1;

    if (settle) {
        // It drops a pixel at a time to what is below or the water.
        for (Fixed at = y; at.whole() < match.data.frame.water_level; at += Fixed::from_int(1)) {
            if (find_collision(match, id, x, at, entity.shape, entity.collides_with) != NO_OBJECT) {
                break;
            }

            entity.x = x;
            entity.y = at;
            entity.resting = std::min(entity.resting, 0);
        }
    }

    return id;
}

void receive(OilDrum& drum, const Message& message, MatchDelivery& delivery) {
    switch (message.id) {
    case MessageId::FRAME:
        frame(drum, message, delivery);
        return;
    case MessageId::RENDER:
        // Its sprite and its damage gauge are drawing.
        return;
    case MessageId::EXPLOSION:
        hit_by_explosion(drum, message, delivery);
        return;
    case MessageId::PUSH:
        hit_by_push(drum, message);
        return;
    default:
        receive_as_entity(drum.entity, message, delivery);
        return;
    }
}

}  // namespace wh::sim
