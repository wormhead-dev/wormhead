// SPDX-License-Identifier: GPL-3.0-or-later
#include <manager/manager_sound.hh>

#include <wh/math/wrapping.hh>

#include <utility>
#include <variant>

namespace wh::sim {

SoundSlot manager_slot(ObjectId manager, ManagerSound field) {
    return {.owner = manager, .field = std::to_underlying(field)};
}

void queue_screen_sound(MatchDelivery& delivery, ids::Sound sound, std::int32_t priority, std::int32_t pitch,
                        std::int32_t volume) {
    delivery.emit(SoundQueued{.sound = sound,
                              .priority = priority,
                              .pitch = math::Fixed::from_raw(pitch),
                              .volume = math::Fixed::from_raw(volume),
                              .source = {}});
}

void queue_team_line(MatchDelivery& delivery, std::uint32_t team, ids::SpeechCategory line) {
    queue_screen_sound(delivery, ids::SpeechLine{.team = static_cast<std::uint8_t>(team), .line = line});
}

// The countdown tick.
void queue_countdown_tick(MatchDelivery& delivery, std::int32_t seconds) {
    queue_screen_sound(delivery, ids::EffectSample::TIMER_TICK, MANAGER_SOUND_PRIORITY,
                       math::Fixed::ONE_RAW - math::wrapping_mul(seconds, math::Fixed::ONE_RAW) / 20);
}

std::uint32_t nearest_other_team(const MatchState& match, std::uint32_t team, math::Fixed x, math::Fixed y) {
    std::uint32_t nearest = 0;
    std::int32_t best = 0;

    for (const ObjectId id : match.world.entities.slots()) {
        const auto* node = match.objects.find(id);
        if (node == nullptr || node->removed) {
            continue;
        }

        const auto* worm = std::get_if<Worm>(&node->kind);
        if (worm == nullptr || worm->entity.block.layer != Layer::STANDING_WORMS || worm->block.team == team) {
            continue;
        }

        const std::int32_t distance =
            math::wrapping_add(math::wrapping_abs(math::wrapping_sub(y.raw(), worm->entity.block.y.raw())),
                               math::wrapping_abs(math::wrapping_sub(x.raw(), worm->entity.block.x.raw())));
        if (distance < best || nearest == 0) {
            nearest = worm->block.team;
            best = distance;
        }
    }

    return nearest;
}

std::uint32_t nearest_other_team_or(const MatchState& match, std::uint32_t team, math::Fixed x, math::Fixed y) {
    const std::uint32_t nearest = nearest_other_team(match, team, x, y);
    return nearest != 0 ? nearest : team;
}

}  // namespace wh::sim
