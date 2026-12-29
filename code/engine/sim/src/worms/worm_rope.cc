// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_rope.hh>

#include <manager/lines.hh>
#include <match/send.hh>
#include <turn/shot_policy.hh>
#include <turn/turn_policy.hh>
#include <weapons/traits.hh>
#include <weapons/weapon_settings.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/line.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_parachute.hh>
#include <worms/worm_sound.hh>
#include <worms/worm_teleport.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/messages/weapon_used.hh>

#include <cstdint>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t ROPE_GLYPH = 540;         // the rope flying out
constexpr std::int32_t HANGING_GLYPH = 147;      // on the rope
constexpr std::int32_t REACH_PER_FRAME = 0x140000;  // 20 pixels
constexpr std::int32_t SHORTEST_HOLD = 10;       // pixels, from logic version 35
constexpr std::int32_t SWING_PUSH = 0x1999;      // a walking key's push
constexpr std::int32_t WIND_STEP = 0x40000;      // the up and down keys, 4 pixels
constexpr std::int32_t HANGING_BOOST_ANGLE = 15073;
// The worm's lines about its ropes (texts 0x6B3..0x6B5), in its team's voice.
constexpr std::int32_t ROPE_LINE_BANK = 17;

// The aim facing the worm's way, halved into the rope's angle.
std::int32_t rope_angle_from_aim(const WormBlock& block) {
    const std::int32_t aim = block.facing < 0 ? wrapping_sub(0x20000, block.aim_angle) : block.aim_angle;
    return aim / 2;
}

// The rope's aim limits, unless the scheme lifts them
// (SettingsBlock::rope_aim_unlimited).
void limit_aim(Worm& worm, const MatchState& match) {
    if (!match.settings.rope_aim_unlimited) {
        worm.block.aim_angle = limit_rope_aim(worm.block.aim_angle, match);
    }
}

// Whether the rope still flies with the worm in its state: in the air and
// while it throws, standing from rules 151, stuck from rules 484; in any
// other state only while the turn runs, and then in a slow fall before
// rules 77 or a tumble from them.
bool rope_keeps_flying(const Worm& worm, const MatchState& match) {
    const Rules rules = match.settings.rules();

    switch (state_of(worm)) {
    case WormState::SHOOTING_ROPE:
    case WormState::KNOCKED:
    case WormState::JUMP_WIND_UP:
    case WormState::JUMPING:
    case WormState::LANDING:
    case WormState::FALLING:
        return true;
    case WormState::STUCK:
        if (rules.stuck_worm_keeps_rope()) {
            return true;
        }

        break;
    case WormState::IDLE:
    case WormState::IDLE_BLOCKED:
        if (rules.idle_worm_keeps_rope()) {
            return true;
        }

        break;
    default:
        break;
    }

    const WormBlock& block = worm.block;
    if (block.has_turn == 0 || block.turn_ending != 0) {
        return false;
    }

    if (!rules.new_tumble_state()) {
        return math::wrapping_abs(worm.entity.block.speed_y.raw()) < 0x80000;
    }

    return state_of(worm) == WormState::TUMBLING_NEW;
}

// The weapon fires at the cursor's target: a
// targeted weapon, a homing shot charged or dropped, the Teleport and the
// Girder.
bool needs_target(const WeaponDef& weapon) {
    switch (weapon.aim_style) {
    case AimStyle::TARGETED:
        return true;
    case AimStyle::AIMED:
        return firing_mode(weapon) == FiringMode::CHARGED && first_shot_of(weapon).flight == Flight::HOMING;
    case AimStyle::PLACED:
        return placing_mode(weapon) == PlacingMode::DROPPED && first_shot_of(weapon).flight == Flight::HOMING;
    case AimStyle::IN_PLACE:
        return in_place_type(weapon) == InPlaceType::TELEPORT || in_place_type(weapon) == InPlaceType::GIRDER;
    default:
        return false;
    }
}

}  // namespace

namespace {

constexpr std::int32_t ROPE_SOUND_PRIORITY = 3;

}  // namespace

void throw_rope(Worm& worm, std::int32_t angle, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    TurnSync& sync = match.transient.sync;
    if (sync.snapshot_taken == 0 && sync.replaying == 0) {
        sync.ready = 1;
    }

    const auto options = static_cast<std::uint32_t>(weapon_def(match.setup, Weapon::NINJA_ROPE).options);

    if (block.rope_used == 0) {
        const auto ropes = static_cast<std::int8_t>(options & 0xFF);
        block.ropes_left = ropes >= 0 ? ropes + 1 : ropes;
    }

    block.rope_max_reach = 21 * static_cast<std::int32_t>((options >> 8) & 0xFF) / 5;
    block.rope_angle = angle;
    block.rope_reach = 0;
    block.rope_reach_fixed = 0;
    block.rope_flying = 1;
    // The rope's shot, heard from the worm; the camera is drawing.
    queue_sound_at(delivery, worm.entity.block, ids::EffectSample::NINJA_ROPE_FIRE, ROPE_SOUND_PRIORITY);
}

void enter_shooting_rope(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    limit_aim(worm, match);
    reset_animation(worm.animation);
    queue_animation(worm.animation, ROPE_GLYPH, worm.block.aim_angle, match);
    throw_rope(worm, rope_angle_from_aim(worm.block), delivery);
    worm.block.aim_shown = 0;
}

void fly_rope(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    if (block.rope_flying == 0) {
        return;
    }

    if (!rope_keeps_flying(worm, match)) {
        block.rope_flying = 0;
        return;
    }

    block.rope_reach_fixed = wrapping_add(block.rope_reach_fixed, REACH_PER_FRAME);
    const std::int32_t reach = block.rope_reach_fixed >> 16;
    block.rope_reach = reach;

    if (reach >= block.rope_max_reach) {
        block.rope_flying = 0;
        return;
    }

    const Rules rules = match.settings.rules();
    const math::Angle angle{static_cast<std::uint16_t>(block.rope_angle)};
    const std::int32_t sine = math::sine(angle).raw();
    const std::int32_t cosine = math::cosine(angle).raw();
    const std::int32_t x = worm.entity.block.x.raw();
    const std::int32_t y = worm.entity.block.y.raw();
    // Before rules 107 the rope flies from the worm's whole pixel.
    const std::int32_t from_x = rules.rope_from_exact_position() ? x : x & ~0xFFFF;
    const std::int32_t from_y = rules.rope_from_exact_position() ? y : y & ~0xFFFF;
    const std::int32_t caught = cast_ray(match, from_x, from_y, sine, cosine, reach);
    if (caught < 0) {
        return;
    }

    if (block.rope_used == 0 &&
        !turn_policy(match).shots().shot_available(match, block.team, weapon_kind(block.weapon))) {
        // The window's last shot went to another team while the rope flew:
        // it drops instead of attaching as a free shot.
        block.rope_flying = 0;
        return;
    }

    const std::int32_t anchor_x = wrapping_add(x, wrapping_mul(caught, sine));
    const std::int32_t anchor_y = wrapping_add(y, wrapping_mul(caught, cosine));
    block.rope_flying = 0;
    // The rope's catch, heard from where it caught; the camera is drawing.
    queue_sound_at_point(delivery, Fixed::from_raw(anchor_x), Fixed::from_raw(anchor_y),
                         ids::EffectSample::NINJA_ROPE_IMPACT, ROPE_SOUND_PRIORITY);

    if (!rules.rope_holds_without_fitting()) {
        // Before rules 35 the worm is fitted round its place.
        if (!hold_line_around(match, delivery.self(), anchor_x, anchor_y)) {
            return;
        }
    } else if (caught < SHORTEST_HOLD ||
               !attach_line(match, worm.entity, anchor_x, anchor_y, wrapping_mul(caught, Fixed::ONE_RAW),
                            math::wrapping_neg(block.rope_angle))) {
        return;
    }

    WormRecord& record = record_of(match, worm);
    ++record.use_counts[0];

    if (block.ropes_left > 0) {
        --block.ropes_left;
    }

    record.turn_running = 0;
    set_state(worm, WormState::NINJA_ROPE, delivery);

    if (block.rope_used == 0) {
        // The turn's first rope is its shot.
        ++block.shots;
        send_manager(delivery, WeaponUsed{.team = static_cast<std::int32_t>(block.team),
                                          .worm = static_cast<std::int32_t>(block.slot),
                                          .shots = block.shots,
                                          .shot_limit = block.shot_limit,
                                          .burst_shots = block.burst_shots,
                                          .burst_length = block.burst_length,
                                          .repeats_pending = 0,
                                          .weapon = weapon_kind(block.weapon)});
        weapon_put_away(worm, delivery);
    }

    block.rope_used = 1;
}

void enter_rope(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    reset_animation(worm.animation);
    queue_animation(worm.animation, HANGING_GLYPH, match);
    const auto counted = static_cast<std::int8_t>(weapon_def(match.setup, Weapon::NINJA_ROPE).options & 0xFF);
    if (counted <= 0) {
        return;
    }

    // "No ropes left", "one rope left", or how many: the count's line keeps
    // the queue unless the plural lines are on.
    const std::int32_t left = worm.block.ropes_left;
    const bool clear = left <= 1 || match.setup.plural_speech == 0;
    say(delivery, wrapping_add(worm.block.speech_bank, ROPE_LINE_BANK), clear ? 1 : 0,
        count_left_text(left, match.setup.plural_speech != 0));
}

void tick_rope(Worm& worm, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();
    const WormBlock& block = worm.block;
    EntityBlock& entity = worm.entity.block;
    const std::int32_t lean = wrapping_mul(block.facing, static_cast<std::int32_t>(entity.angle));
    set_animation_value(worm.animation, wrapping_sub(math::wrapping_neg(lean) & 0xFFFF, 0xBE00));
    entity.boost_angle = HANGING_BOOST_ANGLE;

    if (match.setup.control_rules == 0 && (block.has_turn == 0 || block.turn_ending != 0)) {
        set_state(worm, WormState::IDLE, delivery);
    }
}

void rope_keys(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    block.thrusting = 0;
    const std::int32_t direction =
        wrapping_sub(static_cast<std::int32_t>(block.right_held), static_cast<std::int32_t>(block.left_held));
    if (direction != 0) {
        impulse(delivery, delivery.self(), wrapping_mul(direction, SWING_PUSH), SWING_PUSH, 0);
        block.thrusting = 1;
    }

    const std::int32_t length = worm.entity.block.arc_phase;

    if (block.up_held != 0) {
        set_line_length(match, delivery.self(), wrapping_sub(length, WIND_STEP));
        return;
    }

    if (block.down_held != 0 && length < wrapping_mul(block.rope_max_reach, Fixed::ONE_RAW)) {
        set_line_length(match, delivery.self(), wrapping_add(length, WIND_STEP));
    }
}

namespace {

// What the weapon in hand does
// in the air; whether it did anything.
bool use_in_air(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr || block.active == 0) {
        return false;
    }

    if (weapon->aim_style == AimStyle::PLACED) {
        mark_turn_ready(match);
        return drop_placed_weapon(worm, delivery);
    }

    if (weapon->aim_style != AimStyle::IN_PLACE) {
        return false;
    }

    switch (in_place_type(*weapon)) {
    case InPlaceType::NINJA_ROPE: {
        if (block.rope_flying != 0) {
            return true;
        }

        if (block.rope_used == 0 &&
            !turn_policy(match).shots().shot_available(match, block.team, weapon_kind(block.weapon))) {
            return true;
        }

        const bool can_rethrow =
            match.settings.super_weapons != SuperWeapons::OFF && match.settings.rules().super_rope_rethrows();
        if (!can_rethrow && block.rope_used != 0) {
            return true;
        }

        if (can_rethrow && turn_policy(match).shots().rope_rethrow_starts_new_shot(match)) {
            block.rope_used = 0;
        }

        limit_aim(worm, match);
        mark_turn_ready(match);
        throw_rope(worm, rope_angle_from_aim(block), delivery);
        return true;
    }
    case InPlaceType::PARACHUTE:
        mark_turn_ready(match);
        open_parachute(worm, delivery);
        return true;
    case InPlaceType::FIRE_PUNCH:
    case InPlaceType::DRAGON_BALL:
    case InPlaceType::KAMIKAZE:
    case InPlaceType::PNEUMATIC_DRILL:
    case InPlaceType::UTILITY:
        mark_turn_ready(match);
        use_in_place_in_flight(worm, delivery);
        return true;
    default:
        return false;
    }
}

// What the weapon in hand does from a
// rope, jet pack, bungee or parachute; whether it did anything.
bool use_while_hanging(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr || block.active == 0) {
        return false;
    }

    switch (weapon->aim_style) {
    case AimStyle::AIMED:
        if (firing_mode(*weapon) != FiringMode::CHARGED) {
            return false;
        }

        mark_turn_ready(match);
        drop_charged_shot(worm, delivery);
        return true;
    case AimStyle::PLACED:
        mark_turn_ready(match);
        return drop_placed_weapon(worm, delivery);
    case AimStyle::TARGETED:
        mark_turn_ready(match);
        fire_targeted_in_flight(worm, delivery);
        return true;
    case AimStyle::IN_PLACE:
        switch (in_place_type(*weapon)) {
        case InPlaceType::SURRENDER:
        case InPlaceType::SKIP_GO:
        case InPlaceType::SELECT_WORM:
            if (match.setup.control_rules < 2) {
                return false;
            }

            mark_turn_ready(match);
            use_in_place_in_flight(worm, delivery);
            return true;
        case InPlaceType::PNEUMATIC_DRILL:
        case InPlaceType::TELEPORT:
        case InPlaceType::NUCLEAR_BOMB:
        case InPlaceType::GIRDER:
        case InPlaceType::UTILITY:
        case InPlaceType::EARTH_QUAKE:
        case InPlaceType::SCALES:
        case InPlaceType::ARMAGEDDON:
            mark_turn_ready(match);
            use_in_place_in_flight(worm, delivery);
            return true;
        default:
            return false;
        }
    default:
        return false;
    }
}

// The cursor's target, as a sound's place.
SoundSource target_of(const WormBlock& block) {
    return {.from = Heard::POINT,
            .x = Fixed::from_raw(block.target_x),
            .y = Fixed::from_raw(block.target_y),
            .object = NO_OBJECT};
}

}  // namespace

void fire_in_air(Worm& worm, MatchDelivery& delivery) {
    // A weapon that does nothing in the air beeps at the worm.
    if (!use_in_air(worm, delivery)) {
        warning_beep(delivery, heard_from(delivery.self(), worm.entity.block));
    }
}

void fire_while_hanging(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const Rules rules = match.settings.rules();
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (rules.hanging_fire_checks_weapon()) {
        if (weapon == nullptr) {
            // Nothing in hand: a beep at the worm from rules 462; before
            // rules 43 a status the match data keeps.
            if (rules.empty_hand_beeps()) {
                warning_beep(delivery, heard_from(delivery.self(), worm.entity.block));
            } else if (!rules.empty_hand_without_status()) {
                match.data.random.game_state = GameState::FAULT;
            }

            return;
        }

        // A weapon that needs a target refuses without one, with a beep.
        if (rules.hanging_shot_needs_target() && block.target_direction == 0 &&
            (!rules.only_targeted_weapons_need_target() || needs_target(*weapon))) {
            warning_beep(delivery, target_of(block));
            return;
        }

        if (weapon->aim_style == AimStyle::IN_PLACE && in_place_type(*weapon) == InPlaceType::TELEPORT) {
            const auto clearance = find_clearance(match, delivery.self(), Fixed::from_raw(block.target_x),
                                                  Fixed::from_raw(block.target_y));
            if (!clearance) {
                warning_beep(delivery, target_of(block));
                return;
            }

            block.target_x = clearance->x.raw();
            block.target_y = clearance->y.raw();
        } else if (weapon->aim_style == AimStyle::IN_PLACE && in_place_type(*weapon) == InPlaceType::GIRDER) {
            // From rules 33 a girder without a handle needs no place.
            if ((!rules.handleless_girder_needs_no_place() || block.target_handle != 0) &&
                !girder_target_fits(worm, delivery)) {
                warning_beep(delivery, target_of(block));
                return;
            }
        }
    }

    // A weapon that does nothing here beeps at the worm.
    if (!use_while_hanging(worm, delivery)) {
        warning_beep(delivery, heard_from(delivery.self(), worm.entity.block));
    }
}

void jump_while_flung(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    if (settings.super_weapons == SuperWeapons::OFF) {
        return;
    }

    WormBlock& block = worm.block;
    const Rules rules = settings.rules();
    const auto beep_at_worm = [&] { warning_beep(delivery, heard_from(delivery.self(), worm.entity.block)); };

    // From rules 49 a rope still flying out refuses.
    if (rules.flying_rope_refuses_flung_jump() && block.rope_flying != 0) {
        beep_at_worm();
        return;
    }

    if (rules.flung_jump_fires_weapon()) {
        const WeaponDef* const weapon = weapon_in_hand(worm, match);
        if (weapon == nullptr) {
            // Nothing in hand: a beep from rules 462; before, a status the
            // match data keeps (and a line the frontend shows).
            if (rules.empty_hand_beeps()) {
                beep_at_worm();
            } else {
                match.data.random.game_state = GameState::FAULT;
            }

            return;
        }

        // A weapon that needs a target refuses without one, with a beep.
        if (block.target_direction == 0 && needs_target(*weapon)) {
            warning_beep(delivery, target_of(block));
            return;
        }

        if (weapon->aim_style == AimStyle::IN_PLACE && in_place_type(*weapon) == InPlaceType::TELEPORT) {
            const auto clearance = find_clearance(match, delivery.self(), Fixed::from_raw(block.target_x),
                                                  Fixed::from_raw(block.target_y));
            if (!clearance) {
                warning_beep(delivery, target_of(block));
                return;
            }

            block.target_x = clearance->x.raw();
            block.target_y = clearance->y.raw();
        } else if (weapon->aim_style == AimStyle::IN_PLACE && in_place_type(*weapon) == InPlaceType::GIRDER &&
                   block.target_handle != 0 && !girder_target_fits(worm, delivery)) {
            warning_beep(delivery, target_of(block));
            return;
        }
    }

    // The game log's line for a weapon that went off is not the
    // simulation's.
    if (use_while_hanging(worm, delivery)) {
        return;
    }

    if (settings.super_weapons >= SuperWeapons::ALSO_IN_AIR && use_in_air(worm, delivery)) {
        // Rules 41 to 84 let a rope be thrown again.
        if (rules.flung_jump_rethrows_rope()) {
            block.rope_used = 0;
        }

        return;
    }

    beep_at_worm();
}

}  // namespace wh::sim
