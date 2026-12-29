// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_bungee.hh>

#include <manager/turn.hh>
#include <teams/team_effects.hh>
#include <turn/shot_policy.hh>
#include <turn/turn_policy.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/line.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_sound.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <optional>

namespace wh::sim {

namespace {

constexpr std::int32_t BUNGEE_LINE_PRIORITY = 3;

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

// The speed whose fall the drop must beat: 8 pixels a frame.
constexpr std::int32_t RELEASE_SPEED = 0x80000;
// The search below the worm: 6 pixels at a time, then back up a pixel at a
// time, up to 5, out of what it hits.
constexpr std::int32_t SEARCH_STEP = 0x60000;
constexpr std::int32_t BACK_OFF_STEPS = 5;
// The line it drops on is 12 pixels long, pointing up.
constexpr std::int32_t DROP_LENGTH = 0xC0000;
constexpr std::int32_t STRAIGHT_UP = 0x8000;
// The rest length is the drop less 50 pixels.
constexpr std::int32_t REST_SHORTFALL = 0x320000;
// The stretch speed's bounds, its damping and the keys' pull.
constexpr std::int32_t MOST_STRETCH = 0x40000;
constexpr std::int32_t STRETCH_DAMPING = 65208;
constexpr std::int32_t KEY_PULL = 3276;
// The body's sprite on the line, and its turn's offset.
constexpr std::int32_t HANGING_GLYPH = 0x1000092;
constexpr std::int32_t BODY_TURN = 34304;

bool collides(MatchState& match, ObjectId self, const EntityBlock& entity, Fixed x, Fixed y, std::uint32_t layers) {
    return find_collision(match, self, x, y, entity.shape, layers) != NO_OBJECT;
}

// How far the worm falls, a frame at a time, before its speed reaches the
// release speed less a frame's gravity, as WA.exe counts it (wrapping at 32
// bits). Nothing when it never does: the speed repeats every 2 ** (32 - the
// trailing zero bits of the gravity) frames, so a speed that has not got
// there by then never does, and WA.exe loops for ever (no gravity and slower
// than the release speed).
std::optional<std::int32_t> fall_to_release(std::int32_t gravity, std::int32_t speed) {
    const std::uint64_t period = std::uint64_t{1} << (32 - std::countr_zero(static_cast<std::uint32_t>(gravity)));
    const std::int32_t release = wrapping_sub(RELEASE_SPEED, gravity);
    std::int32_t fall = 0;
    for (std::uint64_t frame = 0; frame < period; ++frame) {
        fall = wrapping_add(fall, speed);
        speed = wrapping_add(speed, gravity);

        if (speed >= release) {
            return fall;
        }
    }

    return std::nullopt;
}

}  // namespace

void bungee_off_ledge(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    EntityBlock& entity = worm.entity.block;
    const ObjectId self = delivery.self();
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr || block.has_turn == 0 || block.turn_ending != 0 || weapon->aim_style != AimStyle::IN_PLACE ||
        in_place_type(*weapon) != InPlaceType::BUNGEE) {
        return;
    }

    if (!turn_policy(match).shots().shot_available(match, block.team, weapon_kind(block.weapon))) {
        return;
    }

    // How far the worm falls before it reaches the release speed.
    const std::optional<std::int32_t> falls = fall_to_release(felt_gravity(match), entity.speed_y.raw());
    if (!falls) {
        // WA.exe hangs here; the worm stays off the line (deviations.hh).
        match.deviations.note(Deviation::BUNGEE_NEVER_RELEASED);
        return;
    }

    const std::int32_t fall = *falls;
    // How far it drops: to what it would hit below, or the water.
    const std::uint32_t layers =
        0x20406U | (match.setup.control_rules >= 3 ? 0x20U : 0U) | (match.setup.control_rules >= 8 ? 0x10U : 0U);
    const Fixed x = entity.x;
    const Fixed start = entity.y;
    const Fixed water = Fixed::from_raw(wrapping_mul(match.data.frame.water_level, Fixed::ONE_RAW));
    Fixed y = start + Fixed::from_raw(SEARCH_STEP);
    bool hit = false;
    while (y < water) {
        if (collides(match, self, entity, x, y, layers)) {
            hit = true;
            break;
        }

        y += Fixed::from_raw(SEARCH_STEP);
    }

    if (!hit) {
        y = water;
    }

    for (std::int32_t step = 0; hit && step < BACK_OFF_STEPS; ++step) {
        y -= Fixed::from_int(1);
        hit = collides(match, self, entity, x, y, layers);
    }

    const std::int32_t drop = wrapping_sub(y.raw(), start.raw());
    if (drop < wrapping_sub(fall, SEARCH_STEP)) {
        return;
    }

    const std::int32_t rest = match.settings.rules().bungee_rest_in_fixed_point()
                                  ? static_cast<std::int32_t>((static_cast<std::int64_t>(drop) * 0xE000) >> 16)
                                  : wrapping_mul(drop, 7) / 8;
    block.bungee_rest_length = wrapping_sub(rest, REST_SHORTFALL);
    // It drops 12 pixels on the line, through anything but the landscape
    // from logic version 114.
    block.burst_shots = 1;
    block.burst_length = 1;
    const std::uint32_t saved_layers = entity.collides_with;

    if (match.settings.rules().bungee_drops_through_objects()) {
        entity.collides_with = layer_bit(Layer::LANDSCAPE);
    }

    const bool moved = move_to(match, self, x, start + Fixed::from_raw(DROP_LENGTH));
    worm.entity.block.collides_with = saved_layers;

    if (!moved) {
        return;
    }

    // The game log's line is not the simulation's.
    attach_line(match, worm.entity, x.raw(), start.raw(), DROP_LENGTH, STRAIGHT_UP);
    set_state(worm, WormState::BUNGEE, delivery);

    if (match.settings.rules().bungee_holds_physics()) {
        hold_physics(match, 12);
    }

    // The camera looks, and the team calls out.
    queue_sound_at(delivery, worm.entity.block, team_line(worm, ids::SpeechCategory::BUNGEE), BUNGEE_LINE_PRIORITY);
    ++block.shots;
    static_cast<void>(fire(worm, delivery));
    weapon_put_away(worm, delivery);
}

void enter_bungee(Worm& worm, MatchState& match) {
    // The body hangs (from logic version 8 the sprite's key carries bit 24).
    reset_animation(worm.animation);
    queue_animation(worm.animation, HANGING_GLYPH, match);
    worm.entity.block.boost_angle = 30146;
}

void tick_bungee(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    // The body turns with the line (the rule before logic version 8 is
    // older than any stream here).
    const auto turned =
        static_cast<std::uint16_t>(wrapping_mul(static_cast<std::int32_t>(worm.entity.block.angle), block.facing));
    set_animation_value(worm.animation, static_cast<std::int32_t>(turned) + BODY_TURN);
    const std::int32_t length = worm.entity.block.arc_phase;
    block.bungee_stretch =
        std::clamp(wrapping_add(block.bungee_stretch, wrapping_sub(block.bungee_rest_length, length) / 300),
                   -MOST_STRETCH, MOST_STRETCH);

    if (!set_line_length(match, delivery.self(), wrapping_add(block.bungee_stretch, length))) {
        block.bungee_stretch = wrapping_mul(block.bungee_stretch, -3) / 5;
    }

    block.bungee_stretch =
        static_cast<std::int32_t>((static_cast<std::int64_t>(block.bungee_stretch) * STRETCH_DAMPING) >> 16);

    if (match.setup.control_rules == 0 && (block.has_turn == 0 || block.turn_ending != 0)) {
        set_state(worm, WormState::IDLE, delivery);
    }
}

void bungee_keys(Worm& worm, MatchDelivery& delivery) {
    WormBlock& block = worm.block;
    block.thrusting = 0;
    const std::int32_t direction =
        wrapping_sub(static_cast<std::int32_t>(block.right_held), static_cast<std::int32_t>(block.left_held));
    if (direction != 0) {
        impulse(delivery, delivery.self(), wrapping_mul(direction, KEY_PULL), 0, 0);
        block.thrusting = 1;
    }

    if (block.up_held != 0) {
        block.bungee_stretch = wrapping_sub(block.bungee_stretch, KEY_PULL);
    } else if (block.down_held != 0) {
        block.bungee_stretch = wrapping_add(block.bungee_stretch, KEY_PULL);
    }
}

}  // namespace wh::sim
