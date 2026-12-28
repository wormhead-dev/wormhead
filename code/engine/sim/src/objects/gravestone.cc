// SPDX-License-Identifier: GPL-3.0-or-later
// A gravestone (the object's handler): it settles where the worm died,
// sinks if it falls in the water and goes once it is below the map's
// bottom.
#include <objects/gravestone.hh>

#include <manager/turn.hh>
#include <match/bubbles.hh>
#include <match/camera.hh>
#include <match/countdowns.hh>
#include <match/draws.hh>
#include <match/handlers.hh>
#include <match/handles.hh>
#include <match/object_random.hh>
#include <match/registry.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/explosions.hh>
#include <world/physics.hh>

#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/push.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;

// Under water a gravestone collides with nothing but the water's layer.
constexpr std::uint32_t SUNK_LAYERS = layer_bit(Layer::WATER);
// Its world list, its collision shape and the layers it collides
// with.
constexpr std::uint32_t GRAVESTONE_SHAPE = 2;
// Message PUSH's damage (Push::damage).
constexpr std::size_t PUSH_DAMAGE_WORD = offsetof(Push, damage) / sizeof(std::int32_t);
constexpr std::uint32_t GRAVESTONE_LAYERS = layer_bit(Layer::WATER) | layer_bit(Layer::LANDSCAPE);

// Message FRAME.
void frame(Gravestone& gravestone, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    EntityBlock& entity = gravestone.entity.block;
    GravestoneBlock& block = gravestone.block;
    if (physically_active(entity)) {
        touch_handle(match, block.handle_slot);
        record_focus(match, entity.x, entity.y, FocusReason::MOVING_GRAVESTONE);
        hold_physics(match, 12);
    }

    if (entity.drowned != 0 && block.has_drowned == 0) {
        entity.collides_with = SUNK_LAYERS;
        block.has_drowned = 1;
    }

    if (entity.y.whole() >= match.data.frame.lowest_spawn_y) {
        // When it goes: its handle goes back, then the entity.
        release_handle(match, block.handle_slot);
        destroy_entity(delivery, delivery.self());
        return;
    }

    block.sprite_spin += 1310;

    if (block.has_drowned != 0) {
        block.bubble_phase += 0x4000;

        while (block.bubble_phase >= Fixed::ONE_RAW) {
            block.bubble_phase -= Fixed::ONE_RAW;
            release_bubble(delivery, {.x = entity.x, .y = entity.y, .sizing = BubbleSizing::LOW_QUARTER});
        }
    }
}

}  // namespace

ObjectId spawn_gravestone(MatchDelivery& delivery, std::int32_t team, Fixed x, Fixed y, std::int32_t facing) {
    MatchState& match = delivery.context();
    const ObjectId owner = find_team(match.objects, team);
    if (owner == NO_OBJECT) {
        match.unported.note("a gravestone without its team");
        return NO_OBJECT;
    }

    // The spawner clears the object first, then the constructors fill it
    // in.
    Gravestone gravestone{};
    gravestone.entity.block = new_entity_block(match, Layer::GRAVESTONES, GRAVESTONE_SHAPE);
    gravestone.block.spawn_x = x;
    gravestone.block.spawn_y = y;
    gravestone.block.team = team;
    gravestone.block.spin = facing;
    const ObjectId id = add_object(match, owner, std::move(gravestone));
    join_world(match, id, Layer::GRAVESTONES);
    Gravestone& placed = match.objects.get<Gravestone>(id);
    placed.block.handle_slot = take_handle(match);
    touch_handle(match, placed.block.handle_slot);
    placed.entity.block.impulse_scale = Fixed::from_raw(0x8000);
    placed.entity.block.collides_with = GRAVESTONE_LAYERS;
    // Where the worm was, unless something is in the way: then it stays
    // above the map and falls in.
    move_to(match, id, x, y);
    EntityBlock& entity = match.objects.get<Gravestone>(id).entity.block;
    entity.bounce_x = Fixed::from_raw(0x9999);
    entity.bounce_y = Fixed::from_raw(0x9999);
    entity.speed_x = {};
    entity.wind_scale = {};
    entity.speed_y = Fixed::from_int(-2);
    entity.mass = Fixed::from_raw(Fixed::ONE_RAW);
    entity.targetable = 1;
    return id;
}

void receive(Gravestone& gravestone, const Message& message, MatchDelivery& delivery) {
    switch (message.id) {
    case MessageId::FRAME:
        receive_as_entity(gravestone.entity, message, delivery);
        frame(gravestone, delivery);
        return;
    case MessageId::EXPLOSION:
        // Under water explosions leave it alone; otherwise it takes the
        // push, keeps none of its sideways speed and forgets the hit.
        if (gravestone.block.has_drowned == 0) {
            receive_as_entity(gravestone.entity, message, delivery);
            gravestone.entity.block.speed_x = {};
            gravestone.entity.block.impulse_total = 0;
        }

        return;
    case MessageId::PUSH:
        if (gravestone.block.has_drowned == 0) {
            // It takes the push without its damage (word 5), and clears the
            // damage for the objects after it too.
            if (message.shared.size() > PUSH_DAMAGE_WORD) {
                message.shared[PUSH_DAMAGE_WORD] = 0;
            }

            Payload words{};
            const std::size_t count = std::min(message.payload.size(), words.size());
            std::ranges::copy(message.payload.first(count), words.begin());

            if (count > PUSH_DAMAGE_WORD) {
                words[PUSH_DAMAGE_WORD] = 0;
            }

            Message cleared = message;
            cleared.payload = std::span<const std::int32_t>(words).first(count);
            receive_as_entity(gravestone.entity, cleared, delivery);
            gravestone.entity.block.speed_x = {};
        }

        return;
    default:
        // Drawing (message RENDER) aside, the base entity's handler; a gravestone
        // owns nothing.
        if (message.id != MessageId::RENDER) {
            receive_as_entity(gravestone.entity, message, delivery);
        }

        return;
    }
}

}  // namespace wh::sim
