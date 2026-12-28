// SPDX-License-Identifier: GPL-3.0-or-later
// The landscape entity: the background's wind and the explosions' craters
// (the landscape object's handler). Its water waves, debris and sky are
// drawing state the presentation tick advances.
#include <effects/effects.hh>
#include <match/draws.hh>
#include <match/handlers.hh>
#include <match/registry.hh>
#include <teams/team_effects.hh>
#include <world/crater.hh>
#include <world/explosions.hh>
#include <world/wind.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/events/explosion_effects.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/messages/set_wind_target.hh>

#include <cstdint>
#include <utility>

namespace wh::sim {

namespace {

// The blast's sound for the step's end, heard from where it went off
// (the step's sound queue to its point).
void queue_blast_sound(MatchDelivery& delivery, const Explosion& blast, ids::EffectSample sound,
                       std::int32_t priority) {
    delivery.emit(SoundQueued{.sound = sound,
                              .priority = priority,
                              .source = {.from = Heard::POINT, .x = blast.x, .y = blast.y, .object = NO_OBJECT}});
}

// The whole pixel the crater code takes from a 16.16 coordinate: the
// coordinate's high word, read as a signed 16-bit value.
std::int32_t pixel_of(math::Fixed value) {
    return static_cast<std::int16_t>(static_cast<std::uint32_t>(value.raw()) >> 16);
}

// Messages EXPLOSION and EXPLOSION_WARNING: the explosion's sound, the crater, the embers and
// the rings of smoke. The debris the landscape keeps for the sky, from
// the detail level 3 up, is drawing state.
void explosion(LandscapeEntity&, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    // 118's words are an explosion's too.
    const auto blast = decode<Explosion>(message);
    const std::int32_t multiplier = damage_multiplier(match, blast.team);
    delivery.emit(ExplosionEffects{.blast = blast,
                                   .cause = message.id,
                                   .secondary_random = match.data.random.secondary_random,
                                   .crater_radius = math::wrapping_mul(blast.strength, multiplier)});

    // Its sound: one of three explosions by the draw's low byte, or for the
    // minigun's to the Uzi's a ricochet one time in sixteen.
    if (blast.kind == BlastKind::PLAIN) {
        const std::uint32_t drawn = draw_secondary_random(match);
        queue_blast_sound(
            delivery, blast,
            static_cast<ids::EffectSample>(std::to_underlying(ids::EffectSample::EXPLOSION1) + (drawn & 0xFFU) % 3), 7);
    } else if (blast.kind >= BlastKind::MINIGUN && blast.kind <= BlastKind::UZI &&
               (draw_secondary_random(match) & 0xFU) == 0) {
        queue_blast_sound(delivery, blast, ids::EffectSample::RICOCHET, 6);
    }

    cut_crater(match, math::wrapping_mul(blast.strength, multiplier), pixel_of(blast.x), pixel_of(blast.y));
    // strength / 6 embers at speeds up to strength / 8.
    constexpr std::int32_t EMBER_SHARE = 6;
    constexpr std::int32_t SPEED_SHARE = 8;
    constexpr std::int32_t LEAST_SPEED = 2;
    const std::int32_t scale = math::Fixed::from_int(blast.strength).raw() / SPEED_SHARE + LEAST_SPEED;
    throw_embers(delivery, blast.x, blast.y, blast.strength / EMBER_SHARE, scale);
    throw_rings(delivery, blast.kind, blast.x, blast.y, blast.strength);
}

}  // namespace

void receive(LandscapeEntity& landscape, const Message& message, MatchDelivery& delivery) {
    switch (message.id) {
    case MessageId::SET_WIND_TARGET:
        landscape.block.target_wind = decode<SetWindTarget>(message).wind;
        return;
    case MessageId::FRAME:
        receive_as_entity(landscape.entity, message, delivery);
        landscape.block.wind = ease_wind(landscape.block.wind, landscape.block.target_wind);
        return;
    case MessageId::EXPLOSION:
    case MessageId::EXPLOSION_WARNING:
        explosion(landscape, message, delivery);
        return;
    default:
        // Drawing and the presentation tick (messages RENDER and PRESENTATION) aside, the
        // base entity's handler.
        if (message.id != MessageId::RENDER && message.id != MessageId::PRESENTATION) {
            receive_as_entity(landscape.entity, message, delivery);
        }

        return;
    }
}

}  // namespace wh::sim
