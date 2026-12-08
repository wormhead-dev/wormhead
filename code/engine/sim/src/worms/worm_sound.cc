// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_sound.hh>

#include <world/entity_sound.hh>
#include <worms/worm.hh>

#include <wh/math/fixed.hh>

#include <utility>

namespace wh::sim {

namespace {

// Above this height a popped worm is heard from its target point.
constexpr std::int32_t POP_CEILING = -655360000;  // -10000 pixels, 16.16
constexpr std::int32_t ACTION_PRIORITY = 3;
constexpr std::int32_t BEEP_PRIORITY = 8;

}  // namespace

SoundSlot worm_slot(ObjectId worm, WormSound field) { return {.owner = worm, .field = std::to_underlying(field)}; }

ids::Sound team_line(const Worm& worm, ids::SpeechCategory line) {
    return ids::SpeechLine{.team = static_cast<std::uint8_t>(worm.block.team), .line = line};
}

// The worm's second sound.
void restart_voice(const Worm& worm, MatchDelivery& delivery, ids::Sound sound, std::int32_t volume,
                   std::int32_t priority, SoundSlot unless_held_in) {
    const EntityBlock& entity = worm.entity.block;
    const bool pop_far_above = entity.y.raw() <= POP_CEILING && sound == ids::Sound{ids::EffectSample::WORM_POP};
    const SoundSource source =
        pop_far_above ? SoundSource{.from = Heard::POINT,
                                    .x = math::Fixed::from_raw(worm.block.target_x),
                                    .y = math::Fixed::from_raw(worm.block.target_y),
                                    .object = NO_OBJECT}
                      : SoundSource{.from = Heard::OBJECT, .x = entity.x, .y = entity.y, .object = delivery.self()};
    delivery.emit(SoundStarted{.sound = sound,
                               .loop = false,
                               .full_volume = false,
                               .retry_while_silent = false,
                               .boing = false,
                               .priority = priority,
                               .volume = math::Fixed::from_raw(volume),
                               .source = source,
                               .slot = worm_slot(delivery.self(), WormSound::VOICE),
                               .unless_held = false,
                               .unless_held_in = unless_held_in});
}

void restart_action(const Worm& worm, MatchDelivery& delivery, ids::Sound sound, bool loop, bool unless_held,
                    std::int32_t volume) {
    delivery.emit(SoundStarted{.sound = sound,
                               .loop = loop,
                               .full_volume = false,
                               .retry_while_silent = false,
                               .boing = false,
                               .priority = ACTION_PRIORITY,
                               .volume = math::Fixed::from_raw(volume),
                               .source = heard_from(delivery.self(), worm.entity.block),
                               .slot = worm_slot(delivery.self(), WormSound::ACTION),
                               .unless_held = unless_held});
}

void stop_action(MatchDelivery& delivery) {
    delivery.emit(SoundStopped{.slot = worm_slot(delivery.self(), WormSound::ACTION)});
}

void warning_beep(MatchDelivery& delivery, const SoundSource& source) {
    delivery.emit(SoundStarted{.sound = ids::EffectSample::WARNING_BEEP,
                               .loop = false,
                               .full_volume = false,
                               .retry_while_silent = false,
                               .boing = false,
                               .priority = BEEP_PRIORITY,
                               .volume = math::Fixed::from_raw(UNIT_SOUND),
                               .source = source,
                               .slot = NO_SLOT,
                               .unless_held = false});
}

void hold_thrust_sounds(const Worm& worm, MatchDelivery& delivery) {
    const SoundSource source = heard_from(delivery.self(), worm.entity.block);
    constexpr std::int32_t THRUST_PRIORITY = 5;
    delivery.emit(SoundHeld{.sound = ids::EffectSample::JET_PACK_LOOP2,
                            .loop = true,
                            .priority = THRUST_PRIORITY,
                            .volume = math::Fixed::from_raw(worm.block.thrust_x),
                            .source = source,
                            .slot = worm_slot(delivery.self(), WormSound::THRUST_LOW)});
    delivery.emit(SoundHeld{.sound = ids::EffectSample::JET_PACK_LOOP1,
                            .loop = true,
                            .priority = THRUST_PRIORITY,
                            .volume = math::Fixed::from_raw(worm.block.thrust_y),
                            .source = source,
                            .slot = worm_slot(delivery.self(), WormSound::THRUST_HIGH)});
}

void release_worm_sounds(const Worm& worm, MatchDelivery& delivery) {
    const SoundSlot action = worm_slot(delivery.self(), WormSound::ACTION);

    if (keeps_weapon_out(state_of(worm))) {
        delivery.emit(SoundSlotReleased{.slot = action});
    } else {
        delivery.emit(SoundStopped{.slot = action});
    }

    delivery.emit(SoundSlotReleased{.slot = worm_slot(delivery.self(), WormSound::VOICE)});
}

void stop_worm_sounds(MatchDelivery& delivery) {
    for (const WormSound field : {WormSound::ACTION, WormSound::VOICE, WormSound::THRUST_LOW, WormSound::THRUST_HIGH}) {
        delivery.emit(SoundStopped{.slot = worm_slot(delivery.self(), field)});
    }

    stop_own_sound(delivery);
}

}  // namespace wh::sim
