// SPDX-License-Identifier: GPL-3.0-or-later
#include <weapons/projectile_sound.hh>

#include <world/entities.hh>
#include <world/entity_sound.hh>

#include <wh/math/wrapping.hh>

#include <utility>
#include <variant>

namespace wh::sim {

namespace {

constexpr std::int32_t FLIGHT_PRIORITY = 4;
constexpr std::int32_t OWN_PRIORITY = 0;
constexpr std::int32_t CALL_OUT_PRIORITY = 3;
constexpr std::int32_t SAMPLE_MASK = 0xFFFF;
// The world lists a call-out looks in, as bits: the standing and the moving
// worms.
constexpr std::uint32_t CALL_OUT_LAYERS = layer_bit(Layer::STANDING_WORMS) | layer_bit(Layer::MOVING_WORMS);

SoundSlot slot_of(MatchDelivery& delivery, ProjectileSound field) { return projectile_slot(delivery.self(), field); }

// The whole pixels from one coordinate to another: the 32-bit difference
// shifted down, then its size.
std::int32_t pixels_apart(math::Fixed from, math::Fixed to) { return math::wrapping_abs((from - to).whole()); }

}  // namespace

SoundSlot projectile_slot(ObjectId projectile, ProjectileSound field) {
    return {.owner = projectile, .field = std::to_underlying(field)};
}

TableSound table_sound(std::int32_t id) {
    return {.sound = static_cast<ids::EffectSample>(id & SAMPLE_MASK), .loop = (id & TABLE_SOUND_LOOP) != 0};
}

void start_flight_sound(MatchDelivery& delivery, const EntityBlock& entity, std::int32_t id) {
    const TableSound sound = table_sound(id);
    delivery.emit(SoundStarted{.sound = sound.sound,
                               .loop = sound.loop,
                               .full_volume = false,
                               .retry_while_silent = true,
                               .boing = false,
                               .priority = FLIGHT_PRIORITY,
                               .volume = math::Fixed::from_raw(UNIT_SOUND),
                               .source = heard_from(delivery.self(), entity),
                               .slot = slot_of(delivery, ProjectileSound::FLIGHT)});
}

void stop_flight_sound(MatchDelivery& delivery) {
    delivery.emit(SoundStopped{.slot = slot_of(delivery, ProjectileSound::FLIGHT)});
}

void release_flight_sound(MatchDelivery& delivery) {
    delivery.emit(SoundSlotReleased{.slot = slot_of(delivery, ProjectileSound::FLIGHT)});
}

void stop_digging_sound(MatchDelivery& delivery) {
    delivery.emit(SoundStopped{.slot = slot_of(delivery, ProjectileSound::DIGGING)});
}

void hold_digging_sound(MatchDelivery& delivery, const EntityBlock& entity, bool digging, std::int32_t id) {
    if (!digging) {
        delivery.emit(SoundStopped{.slot = slot_of(delivery, ProjectileSound::DIGGING), .keep_waiting = true});
        return;
    }

    const TableSound sound = table_sound(id);
    delivery.emit(SoundStarted{.sound = sound.sound,
                               .loop = sound.loop,
                               .full_volume = false,
                               .retry_while_silent = true,
                               .boing = false,
                               .priority = FLIGHT_PRIORITY,
                               .volume = math::Fixed::from_raw(UNIT_SOUND),
                               .source = heard_from(delivery.self(), entity),
                               .slot = slot_of(delivery, ProjectileSound::DIGGING),
                               .unless_held = true});
}

void restart_own_table_sound(MatchDelivery& delivery, const EntityBlock& entity, std::int32_t id, std::int32_t volume) {
    const TableSound sound = table_sound(id);
    delivery.emit(SoundStarted{.sound = sound.sound,
                               .loop = sound.loop,
                               .full_volume = false,
                               .retry_while_silent = false,
                               .boing = false,
                               .priority = OWN_PRIORITY,
                               .volume = math::Fixed::from_raw(volume),
                               .source = heard_from(delivery.self(), entity),
                               .slot = slot_of(delivery, ProjectileSound::OWN)});
}

void call_out_near_shot(MatchDelivery& delivery, const EntityBlock& shot, ids::SpeechCategory line,
                        std::int32_t reach) {
    const MatchState& match = delivery.context();
    ObjectId nearest = NO_OBJECT;
    std::int32_t best = 0;
    for (const ObjectId id : match.world.entities.slots()) {
        const EntityBase* const other = entity_of(match, id);
        if (other == nullptr || ((1u << (std::to_underlying(other->block.layer) & 31)) & CALL_OUT_LAYERS) == 0) {
            continue;
        }

        const std::int32_t distance =
            math::wrapping_add(pixels_apart(shot.y, other->block.y), pixels_apart(shot.x, other->block.x));
        if (distance <= reach && (nearest == NO_OBJECT || distance < best)) {
            nearest = id;
            best = distance;
        }
    }

    // Its team, as the object is asked for it; only a worm answers.
    const auto* const node = match.objects.find(nearest);
    const auto* const worm = node != nullptr ? std::get_if<Worm>(&node->kind) : nullptr;
    if (worm == nullptr) {
        return;
    }

    queue_sound_at(delivery, shot, ids::SpeechLine{.team = static_cast<std::uint8_t>(worm->block.team), .line = line},
                   CALL_OUT_PRIORITY);
}

}  // namespace wh::sim
