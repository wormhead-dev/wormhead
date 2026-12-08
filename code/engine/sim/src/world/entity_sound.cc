// SPDX-License-Identifier: GPL-3.0-or-later
#include <world/entity_sound.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

namespace wh::sim {

namespace {

constexpr std::int32_t OWN_PRIORITY = 0;
constexpr std::int32_t SPLASH_PRIORITY = 0;

math::Fixed fixed(std::int32_t raw) { return math::Fixed::from_raw(raw); }

SoundSlot own_slot(ObjectId self) { return {.owner = self, .field = ENTITY_SOUND_FIELD}; }

}  // namespace

SoundSource heard_from(ObjectId self, const EntityBlock& entity) {
    return {.from = Heard::OBJECT, .x = entity.x, .y = entity.y, .object = self};
}

void queue_sound_at(MatchDelivery& delivery, const EntityBlock& entity, ids::Sound sound, std::int32_t priority,
                    std::int32_t volume, std::int32_t pitch) {
    delivery.emit(SoundQueued{.sound = sound,
                              .priority = priority,
                              .pitch = fixed(pitch),
                              .volume = fixed(volume),
                              .source = heard_from(delivery.self(), entity)});
}

void queue_sound_at_point(MatchDelivery& delivery, math::Fixed x, math::Fixed y, ids::Sound sound,
                          std::int32_t priority) {
    delivery.emit(SoundQueued{
        .sound = sound, .priority = priority, .source = {.from = Heard::POINT, .x = x, .y = y, .object = NO_OBJECT}});
}

void queue_sound_of(MatchDelivery& delivery, ObjectId object, const EntityBlock& entity, ids::Sound sound,
                    std::int32_t priority) {
    delivery.emit(SoundQueued{.sound = sound, .priority = priority, .source = heard_from(object, entity)});
}

void restart_own_sound(MatchDelivery& delivery, const EntityBlock& entity, ids::Sound sound, std::int32_t volume,
                       bool boing) {
    delivery.emit(SoundStarted{.sound = sound,
                               .loop = false,
                               .full_volume = false,
                               .retry_while_silent = false,
                               .boing = boing,
                               .priority = OWN_PRIORITY,
                               .volume = fixed(volume),
                               .source = heard_from(delivery.self(), entity),
                               .slot = own_slot(delivery.self())});
}

void release_own_sound(MatchDelivery& delivery) { delivery.emit(SoundSlotReleased{.slot = own_slot(delivery.self())}); }

void stop_own_sound(MatchDelivery& delivery) { delivery.emit(SoundStopped{.slot = own_slot(delivery.self())}); }

std::int32_t splash_volume(const EntityBlock& entity) {
    const std::int32_t speed =
        math::wrapping_add(math::wrapping_abs(entity.speed_x.raw()), math::wrapping_abs(entity.speed_y.raw()));
    return speed / 5 + 0x8000;
}

void splash_sound(MatchDelivery& delivery, const EntityBlock& entity) {
    queue_sound_at(delivery, entity, ids::EffectSample::SPLASH, SPLASH_PRIORITY, splash_volume(entity));
}

void skim_sound(MatchDelivery& delivery, const EntityBlock& entity) {
    queue_sound_at(delivery, entity, ids::EffectSample::SPLISH, SPLASH_PRIORITY);
}

}  // namespace wh::sim
