// SPDX-License-Identifier: GPL-3.0-or-later
// A worm's presentation tick (message PRESENTATION): the sim's copy of the
// eased values, which the idle call-out reads.
#include <worms/worm_presentation.hh>

#include <match/realtime.hh>
#include <weapons/traits.hh>
#include <world/entity_sound.hh>
#include <worms/worm.hh>
#include <worms/worm_sound.hh>
#include <worms/worm_weapons.hh>

#include <wh/ids/sound_ids.hh>
#include <wh/math/wrapping.hh>

#include <cstdint>

namespace wh::sim {

namespace {

// The worm calls out after 500 frames idle with its turn.
constexpr std::int32_t IDLE_CALL_TICKS = 500;
constexpr std::int32_t IDLE_CALL_PRIORITY = 8;

// One value of a pair: a twentieth of the way to its target, at least 524,
// arriving once within 524.
void ease_value(EasedValue& eased) {
    constexpr std::int32_t LEAST = 524;
    const std::int32_t gap = math::wrapping_sub(eased.target, eased.value);
    if (math::wrapping_abs(gap) <= LEAST) {
        eased.value = eased.target;
        return;
    }

    auto step = static_cast<std::int32_t>((std::int64_t{3276} * gap) >> 16);
    if (math::wrapping_abs(step) < LEAST) {
        step = step >= 0 ? LEAST : -LEAST;
    }

    eased.value = math::wrapping_add(eased.value, step);
}

// The smooth approach with a least step of 6553: a tenth of the way, at
// least the least step.
void approach(EasedValue& eased) {
    constexpr std::int32_t LEAST = 6553;
    const std::int32_t gap = math::wrapping_sub(eased.target, eased.value);
    const std::int32_t tenth = math::wrapping_abs(static_cast<std::int32_t>((std::int64_t{6553} * gap) >> 16));
    const std::int32_t step = tenth > LEAST ? tenth : LEAST;
    if (math::wrapping_abs(gap) <= step) {
        eased.value = eased.target;
    } else {
        eased.value = math::wrapping_add(eased.value, eased.target < eased.value ? -step : step);
    }
}

// The call-out of a worm idle with its turn.
void call_out(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormShown& shown = worm.shown;
    WormBlock& block = worm.block;

    // WA.exe asks again whether the turn is ending, which
    // idle_with_turn has answered.
    if (block.charge_suspended == 0) {
        // One of two lines, by the frame's 31-frame half.
        const bool odd = (static_cast<std::int32_t>(match.data.frame.frame) / 31 & 1) != 0;
        queue_sound_at(delivery, worm.entity.block,
                       team_line(worm, odd ? ids::SpeechCategory::COME_ON_THEN : ids::SpeechCategory::HELLO),
                       IDLE_CALL_PRIORITY);
        block.idle_ticks = 0;
    }

    // The tags and the aim display show again. With no weapon in hand, or
    // one that aims at neither a point nor with a direction, the camera is
    // asked to look at the worm.
    tag_toward(shown, math::Fixed::ONE_RAW);
    aim_toward(shown, math::Fixed::ONE_RAW);
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    const WeaponTraits traits = weapon != nullptr ? weapon_traits(*weapon) : WeaponTraits{};
    if (traits.aims_at_point == 0 && traits.aims_with_direction == 0) {
        worm.look_requested = 1;
    }
}

}  // namespace

void present_worm(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormShown& shown = worm.shown;
    WormBlock& block = worm.block;
    ease_value(shown.tag_fade);
    ease_value(shown.tag_grow);
    approach(shown.icon_pop);

    if (shown.icon_pop.value != 0 && block.has_turn != 0) {
        tag_toward(shown, 0);
    }

    ease_value(shown.aim_fade);
    ease_value(shown.aim_grow);

    if (realtime_active(match) || !idle_with_turn(worm, match) || block.idle_ticks < IDLE_CALL_TICKS ||
        (shown.aim_fade.value != 0 && shown.tag_fade.value != 0)) {
        return;
    }

    call_out(worm, delivery);
}

void idle_call_out(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (realtime_active(match) && idle_with_turn(worm, match) && worm.block.idle_ticks >= IDLE_CALL_TICKS) {
        call_out(worm, delivery);
    }
}

}  // namespace wh::sim
