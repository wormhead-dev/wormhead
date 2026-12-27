// SPDX-License-Identifier: GPL-3.0-or-later
// The worm's state machine: what entering a state
// does to the worm, and what leaving one undoes.
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/send.hh>
#include <teams/team_records.hh>
#include <turn/immediate_shots.hh>
#include <weapons/launch.hh>
#include <world/collision.hh>
#include <world/entity_sound.hh>
#include <worms/animation.hh>
#include <worms/idle_animations.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_blow_torch.hh>
#include <worms/worm_bungee.hh>
#include <worms/worm_drill.hh>
#include <worms/worm_fire_punch.hh>
#include <worms/worm_jet_pack.hh>
#include <worms/worm_kamikaze.hh>
#include <worms/worm_physics.hh>
#include <worms/worm_rope.hh>
#include <worms/worm_sound.hh>
#include <worms/worm_teleport.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/messages/hold_camera.hh>

#include <cstdlib>

namespace wh::sim {

namespace {

using ids::EffectSample;
using ids::SpeechCategory;
using math::Fixed;

void store_state(Worm& worm, WormState state, MatchState& match) {
    worm.entity.block.state = std::to_underlying(state);
    record_of(match, worm).control_state = state;
}

// It (entering 101, 136 or 139 from another state): the bookkeeping of a
// fall is cleared, and the animation the worm stops in is replaced by its
// idle version.
void clear_fall(Worm& worm, std::int32_t previous_glyph, MatchState& match) {
    WormBlock& block = worm.block;
    block.hard_landing = 0;
    block.knocked_into_flight = 0;
    block.max_impact_x = 0;
    block.max_impact_y = 0;
    block.fall_damage = 0;

    if (team_record(match, block.team).eliminated != 0 && (previous_glyph == 242 || previous_glyph == 448)) {
        return;
    }

    const RosterTeam& roster = match.settings.roster[block.team - 1];
    if (roster.passive != 0 &&
        (previous_glyph == roster.speech_bank + 245 || previous_glyph == roster.speech_bank + 451)) {
        return;
    }

    play_idle_version(worm, previous_glyph, match);
}

// It (entering 134).
void start_swimming(Worm& worm, std::int32_t previous_glyph, MatchState& match) {
    if (previous_glyph == 469) {
        queue_animation(worm.animation, 472, match);
    } else {
        reset_animation(worm.animation);
        queue_animation(worm.animation, 475, match);
    }

    queue_animation(worm.animation, 481, match);
}

}  // namespace

WormRecord& record_of(MatchState& match, const Worm& worm) {
    return worm_record(match, worm.block.team, worm.block.slot);
}

bool keeps_weapon_out(WormState state) {
    // A table over states CHARGING..138.
    const auto index = static_cast<std::uint32_t>(std::to_underlying(state) - std::to_underlying(WormState::CHARGING));
    return index <= 0x22 && (index <= 10 || index == 12 || index == 13 || index == 34);
}

void drop_weapon(Worm& worm, MatchDelivery& delivery) {
    WormBlock& block = worm.block;
    if (block.weapon == 0) {
        return;
    }

    const WormState state = state_of(worm);
    if (state == WormState::AIMING || keeps_weapon_out(state)) {
        set_state(worm, WormState::IDLE, delivery);
    }

    block.weapon = 0;
    block.aim_shown = 0;
    block.shots = 0;
    block.shot_limit = 0;

    if (delivery.context().settings.rules().weapon_away_clears_repeats()) {
        block.repeat_count = 0;
    }
}

void set_state(Worm& worm, WormState state, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    const ObjectId self = delivery.self();
    EntityBlock& entity = worm.entity.block;
    WormBlock& block = worm.block;
    WormState next = state;

    // The scheme's idle-position rule: a worm about to drown goes back to
    // where it last stood idle, once.
    if (settings.capture_idle_position && next == WormState::DROWNING && worm.unhashed.captured == 0 &&
        (!settings.early_emulation || !settings.rules().idle_capture_spares_still_worm() || entity.speed_x.raw() != 0 ||
         entity.x.raw() != worm.unhashed.idle_x)) {
        entity.x = Fixed::from_raw(worm.unhashed.idle_x);
        entity.y = Fixed::from_raw(worm.unhashed.idle_y);
        entity.projectile_physics = 0;
        entity.speed_x = {};
        entity.speed_y = {};
        worm.unhashed.captured = 1;
        next = WormState::IDLE;
    }

    const WormState previous = worm_state_of(entity);

    // Leaving the jet pack, the fuel burned goes to the game log (drawing);
    // from logic version 78 the worm measures the slope once it stops.
    if (previous == WormState::JET_PACK && next != WormState::JET_PACK &&
        settings.rules().jet_pack_exit_probes_ground()) {
        block.probe_ground = 1;
    }

    const AnimationFrame frame = animation_frame(worm.animation);
    const std::int32_t previous_glyph = frame.glyph;

    if (previous == WormState::BLOW_TORCH) {
        leave_blow_torch(worm, delivery);
    } else if (previous == WormState::JET_PACK) {
        block.thrust_y = 0;
        block.thrust_x = 0;
    }

    WormState current = next;
    WormState left = previous;
    bool entering_jump_handled = false;

    if (next == WormState::SWIMMING) {
        entity.steps_past_walls = 0;
        entity.bounce_y = Fixed::from_raw(39321);
        restart_voice(worm, delivery, EffectSample::FREEZE, UNIT_SOUND, WORM_VOICE_PRIORITY);
        current = WormState::SWIMMING;
    } else {
        if (previous == WormState::SWIMMING &&
            (!settings.rules().drowning_swimmer_stays_frozen() || next != WormState::DROWNING)) {
            entity.steps_past_walls = 1;
            entity.bounce_y = {};
            restart_voice(worm, delivery, EffectSample::UN_FREEZE, UNIT_SOUND, WORM_VOICE_PRIORITY);
            left = WormState::SWIMMING;
        }

        if (current == WormState::JUMPING) {
            entity.steps_past_walls = 0;
            entering_jump_handled = true;
        }
    }

    if (!entering_jump_handled && left == WormState::JUMPING) {
        entity.steps_past_walls = 1;
    }

    if (current == WormState::FIRE_PUNCH) {
        entity.collides_with &= ~layer_bit(Layer::STANDING_WORMS);
    } else if (left == WormState::FIRE_PUNCH) {
        entity.collides_with |= layer_bit(Layer::STANDING_WORMS);
    }

    if (current == WormState::PARACHUTE) {
        const WeaponDef& weapon = match.setup.weapons[block.weapon < WEAPON_COUNT ? block.weapon : 0];
        entity.wind_scale = Fixed::from_raw(math::wrapping_mul(weapon.options, Fixed::ONE_RAW) / 100);
        left = previous;
    } else if (left == WormState::PARACHUTE) {
        entity.wind_scale = {};
    }

    if (current == WormState::KAMIKAZE || current == WormState::SUICIDE_BOMBER) {
        entity.settle_hold = 1;
        entity.targetable = 0;
        entity.collides_with = layer_bit(Layer::WATER);
    } else if (left == WormState::KAMIKAZE || left == WormState::SUICIDE_BOMBER) {
        entity.settle_hold = 0;
        entity.targetable = 1;
        entity.collides_with = block.saved_collides_with;
    }

    if (current == WormState::NINJA_ROPE) {
        block.thrusting = 0;
        const auto rope_mode = static_cast<std::uint8_t>(
            static_cast<std::uint32_t>(weapon_def(match.setup, Weapon::NINJA_ROPE).options) >> 16);
        entity.boost_angle = rope_mode != 0 ? 8519 : 15073;
        entity.air_resistance = Fixed::from_raw(rope_mode != 0 ? 64552 : 65208);
    } else if (current == WormState::BUNGEE) {
        block.thrusting = 0;
        entity.boost_angle = 15073;
        entity.air_resistance = Fixed::from_raw(65208);
    } else if (entity.projectile_physics != 0) {
        block.fall_damage = settings.fall_damage;
        worm.entity.arc.clear();
        entity.projectile_physics = 0;
        left = previous;
    } else if (worm_state_of(entity) == WormState::JET_PACK) {
        block.fall_damage = settings.fall_damage;
    }

    entity.speed_scale = Fixed::from_raw(current == WormState::PARACHUTE ? 52428 : Fixed::ONE_RAW);

    if (current == WormState::TELEPORTING) {
        entity.targetable = 0;
        entity.speed_x = {};
        entity.speed_y = {};
        entity.settle_hold = settings.rules().settle_hold_until_released() ? -1 : 1;
    } else if (left == WormState::TELEPORTING) {
        entity.settle_hold = 0;
        entity.targetable = 1;
        block.placement_owed = 0;
    }

    switch (current) {
    case WormState::KNOCKED:
    case WormState::NINJA_ROPE:
    case WormState::BUNGEE:
        change_layer(match, self, Layer::SWINGING_WORMS);
        break;
    case WormState::JET_PACK:
    case WormState::JUMPING:
        change_layer(match, self, Layer::JUMPING_WORMS);
        break;
    case WormState::SWIMMING:
        change_layer(match, self, Layer::FLOATING_WORMS);
        break;
    case WormState::FIRE_PUNCH:
    case WormState::KAMIKAZE:
    case WormState::PNEUMATIC_DRILL:
    case WormState::BLOW_TORCH:
    case WormState::SUICIDE_BOMBER:
    case WormState::LANDING_HARD:
    case WormState::FALLING:
    case WormState::SLIDING:
    case WormState::FLYING:
    case WormState::TUMBLING:
    case WormState::FALLEN:
    case WormState::OFF_SIDE:
    case WormState::DROWNING:
    case WormState::TUMBLING_NEW:
        change_layer(match, self, Layer::MOVING_WORMS);
        break;
    default:
        change_layer(match, self, keeps_weapon_out(current) ? Layer::MOVING_WORMS : Layer::STANDING_WORMS);
        break;
    }

    if (current != WormState::LANDING_HARD) {
        block.hard_landing = 0;
    }

    if (current >= WormState::FALLEN && (current <= WormState::OFF_SIDE || current == WormState::DROWNING)) {
        block.lost_control = 1;
    }

    switch (current) {
    case WormState::TELEPORTING:
    case WormState::JUMP_WIND_UP:
    case WormState::JUMPING:
    case WormState::LANDING:
    case WormState::FALLING:
        break;
    default:
        if (block.has_turn == 0) {
            block.pickup_scan_pending = 0;
        }

        break;
    }

    switch (current) {
    case WormState::IDLE:
    case WormState::STUCK:
    case WormState::IDLE_BLOCKED:
        if (previous != WormState::IDLE_BLOCKED) {
            clear_fall(worm, previous_glyph, match);
            current = next;
        }

        break;
    case WormState::WALKING:
        reset_animation(worm.animation);
        queue_animation(worm.animation, 137, match);
        break;
    case WormState::AIMING:
        enter_aiming(worm, previous, match);
        current = next;
        break;
    case WormState::CHARGING:
        block.weapon_retracting = 0;
        break;
    case WormState::FIRING:
    case WormState::FIRING_AGAIN:
        enter_firing(worm, previous_glyph, delivery);
        break;
    case WormState::RECOIL:
        enter_recoil(worm, frame.value, match);
        current = next;
        break;
    case WormState::BURST_PAUSE:
        enter_between_shots(worm, previous_glyph, frame.value, match);
        current = next;
        break;
    case WormState::FIRE_PUNCH:
        enter_fire_punch(worm, delivery);
        break;
    case WormState::KAMIKAZE:
        enter_kamikaze(worm, delivery);
        break;
    case WormState::PNEUMATIC_DRILL:
        enter_drill(worm, match);
        break;
    case WormState::BLOW_TORCH:
        enter_blow_torch(worm, delivery);
        break;
    case WormState::SHOOTING_ROPE:
        enter_shooting_rope(worm, delivery);
        current = next;
        break;
    case WormState::TELEPORTING:
        enter_teleporting(worm, match);
        break;
    case WormState::AXE:
        reset_animation(worm.animation);
        queue_animation(worm.animation, 400, match);
        break;
    case WormState::KNOCKED:
    case WormState::FLYING:
        reset_animation(worm.animation);
        queue_animation(worm.animation, 148, match);
        entity.angle = 0;
        break;
    case WormState::SETTLING: {
        // The Nuclear Bomb of a worm come to rest: the camera holds no longer
        // and looks at the water below the worm, and it goes off.
        send_registered(delivery, 0, RegistryKind::MANAGER, HoldCamera{});
        set_focus(match, entity.x, Fixed::from_int(match.data.frame.water_level));
        const std::uint32_t kind = block.weapon;
        detonate_nuclear_bomb(delivery, match.setup.weapons[kind < WEAPON_COUNT ? kind : 0],
                              static_cast<std::int32_t>(block.team));
        break;
    }
    case WormState::SUICIDE_BOMBER:
        reset_animation(worm.animation);
        queue_animation(worm.animation, 375, match);
        break;
    case WormState::LANDING_HARD:
        reset_animation(worm.animation);

        if (block.hard_landing != 0) {
            queue_animation(worm.animation, 292, match);
            // One of the six twangs, by the draw's low byte.
            const std::uint32_t twang = (draw_match_random(match) & 0xFFU) % 6;
            restart_voice(worm, delivery, static_cast<EffectSample>(std::to_underlying(EffectSample::TWANG1) + twang),
                          UNIT_SOUND, WORM_VOICE_PRIORITY);
        } else if (previous == WormState::SLIDING) {
            queue_animation(worm.animation, block.max_impact_y <= 0x80000 ? 295 : 298, match);
        }

        current = next;
        block.probe_ground = 1;
        break;
    case WormState::JUMP_WIND_UP:
        if (settings.rules().jump_wind_up_turns_worm()) {
            const std::int32_t direction = math::wrapping_sub(static_cast<std::int32_t>(block.right_held),
                                                              static_cast<std::int32_t>(block.left_held));
            if (direction != 0 && block.facing_locked == 0) {
                block.facing = direction;
            }
        }

        reset_animation(worm.animation);
        queue_animation(worm.animation, 269, match);
        break;
    case WormState::JET_PACK:
        enter_jet_pack(worm, match);
        break;
    case WormState::JUMPING:
        reset_animation(worm.animation);
        queue_animation(worm.animation, block.backflip != 0 ? 279 : 508, match);

        if (block.jump_direction > 0) {
            restart_voice(worm, delivery, team_line(worm, SpeechCategory::JUMP1), UNIT_SOUND, WORM_VOICE_PRIORITY);
        } else if (block.backflip != 0) {
            restart_voice(worm, delivery, EffectSample::WORM_SPRING, UNIT_SOUND, WORM_VOICE_PRIORITY);
        } else {
            restart_voice(worm, delivery, team_line(worm, SpeechCategory::JUMP2), UNIT_SOUND, WORM_VOICE_PRIORITY);
        }

        current = next;
        break;
    case WormState::LANDING: {
        reset_animation(worm.animation);
        const std::int32_t speed_y = entity.speed_y.raw();

        if (previous == WormState::PARACHUTE) {
            queue_animation(worm.animation, 289, match);
        } else if (previous_glyph == 384) {
            queue_animation(worm.animation, 385, match);
        } else if (math::wrapping_abs(speed_y) >= 393216) {
            queue_animation(worm.animation, 275, match);
        } else {
            queue_animation(worm.animation, 272, match);
        }

        // The harder the landing, the louder.
        restart_voice(worm, delivery, EffectSample::WORM_LANDING, math::wrapping_abs(speed_y) / 8, WORM_VOICE_PRIORITY);
        current = next;
        block.probe_ground = 1;
        break;
    }
    case WormState::NINJA_ROPE:
        enter_rope(worm, delivery);
        break;
    case WormState::BUNGEE:
        enter_bungee(worm, match);
        break;
    case WormState::PARACHUTE:
        reset_animation(worm.animation);
        queue_animation(worm.animation, 287, match);
        queue_animation(worm.animation, 288, match);
        break;
    case WormState::FALLING:
        reset_animation(worm.animation);
        queue_animation(worm.animation, 510, match);
        break;
    case WormState::SLIDING:
        reset_animation(worm.animation);
        queue_animation(worm.animation, 513, match);
        break;
    case WormState::TUMBLING:
    case WormState::TUMBLING_NEW:
        reset_animation(worm.animation);
        queue_animation(worm.animation, 149, match);
        break;
    case WormState::FALLEN:
        reset_animation(worm.animation);
        queue_animation(worm.animation, 506, match);
        block.last_words_said = 0;
        entity.speed_x = {};
        entity.speed_y = {};
        entity.spin = 0;
        entity.settle_hold = 1;
        break;
    case WormState::OFF_SIDE:
        reset_animation(worm.animation);
        queue_animation(worm.animation, 640, match);
        entity.collides_with = 2;
        entity.speed_x = {};
        entity.speed_y = {};
        entity.spin = 0;
        entity.settle_hold = 1;
        break;
    case WormState::DROWNING: {
        reset_animation(worm.animation);
        queue_animation(worm.animation, previous == WormState::SWIMMING ? 627 : 640, match);
        entity.collides_with = layer_bit(Layer::WATER);
        // The camera looks at drowning worms and anything more wanted.
        reset_focus(delivery, std::to_underlying(FocusReason::DROWNING_WORM));
        const WormRecord& record = record_of(match, worm);
        if (record.health != 0) {
            const ImmediateShotScope source(match, self);
            spend_health(worm, record.health, true, 1, delivery);
        }

        write_decimal(block.damage_taken, std::span(block.health_text).subspan(9));

        if (!settings.rules().drowning_counted_once() || block.drowning_counted == 0) {
            ++match.transient.drowning_worms;
        }

        block.drowning_counted = 1;
        break;
    }
    case WormState::SWIMMING:
        start_swimming(worm, previous_glyph, match);
        break;
    default:
        break;
    }

    if ((impact_state(previous) || previous == WormState::KNOCKED) && !impact_state(current) &&
        current != WormState::KNOCKED) {
        forget_immediate_shot_object(match, self);
    }
    store_state(worm, current, match);

    switch (previous) {
    case WormState::CHARGING:
    case WormState::FIRING:
    case WormState::RECOIL:
    case WormState::BURST_PAUSE:
    case WormState::FIRE_PUNCH:
    case WormState::KAMIKAZE:
    case WormState::PNEUMATIC_DRILL:
    case WormState::TELEPORTING:
    case WormState::SHOOTING_ROPE:
    case WormState::BLOW_TORCH:
    case WormState::AXE:
    case WormState::SETTLING:
    case WormState::SUICIDE_BOMBER:
    case WormState::FIRING_AGAIN:
        if (!keeps_weapon_out(current) && block.shots == block.shot_limit && previous != WormState::SHOOTING_ROPE &&
            block.repeat_count == 0) {
            weapon_put_away(worm, delivery);
        }

        break;
    default:
        break;
    }

    // The turn stays active while the worm keeps its weapon out (the state
    // may have changed again through the message above).
    const WormState committed = worm_state_of(entity);
    const bool keeps_turn = keeps_weapon_out(committed) || block.rope_flying != 0 || block.repeat_count != 0;
    if (keeps_turn) {
        if (committed != WormState::SETTLING) {
            keep_physics_running(match);
        }

        record_of(match, worm).turn_running = 1;
    } else {
        record_of(match, worm).turn_running = 0;
    }
}

}  // namespace wh::sim
