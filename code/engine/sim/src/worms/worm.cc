// SPDX-License-Identifier: GPL-3.0-or-later
// A worm (the worm's handler): the frame, the physics' message, the keys, and
// the turn's messages.
#include <worms/worm.hh>

#include <match/camera.hh>
#include <match/draws.hh>
#include <match/handlers.hh>
#include <match/handles.hh>
#include <match/realtime.hh>
#include <match/send.hh>
#include <teams/team_records.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/explosions.hh>
#include <world/physics.hh>
#include <world/wind_field.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_presentation.hh>
#include <worms/worm_rope.hh>
#include <worms/worm_sound.hh>
#include <worms/worm_teleport.hh>
#include <worms/worm_weapons.hh>

#include <wh/sim/messages/target_choice.hh>
#include <wh/sim/messages/weapon_choice.hh>
#include <wh/sim/messages/weapon_used.hh>
#include <wh/sim/messages/worm_message.hh>

#include <utility>

namespace wh::sim {

namespace {

// A key pressed during the worm's turn: the manager hears message KEY_PRESSED, an
// armed position lock takes hold, and the record counts the first.
void key_pressed(Worm& worm, MatchDelivery& delivery) {
    WormBlock& block = worm.block;
    send_manager(delivery, KeyPressed{.team = static_cast<std::int32_t>(block.team),
                                      .worm = static_cast<std::int32_t>(block.slot)});

    if (block.position_lock_state == PositionLock::ARMED) {
        block.position_lock_state = PositionLock::HOLDING;
        block.position_lock_x = worm.entity.block.x.raw();
        block.position_lock_y = worm.entity.block.y.raw();
    }

    if (block.turn_counted == 0) {
        ++record_of(delivery.context(), worm).turns_played;
        block.turn_counted = 1;
    }
}

// The worm's frame's front tables for messages WALK_LEFT..51: a key that counts
// touches the worm's handle and restarts its idle count.
void front_tables(Worm& worm, MessageId id, const Message& message, MatchDelivery& delivery) {
    bool counts = false;

    switch (id) {
    case MessageId::WALK_LEFT:
    case MessageId::WALK_RIGHT:
    case MessageId::FACE_LEFT:
    case MessageId::FACE_RIGHT:
    case MessageId::JUMP:
    case MessageId::BACKFLIP:
    case MessageId::FIRE:
        counts = true;
        break;
    case MessageId::AIM_UP:
    case MessageId::AIM_DOWN:
        counts = worm.block.active != 0;
        break;
    case MessageId::SELECT_WEAPON:
        counts = decode<SelectWeapon>(message).announce != 0 && worm.block.has_turn != 0;
        break;
    case MessageId::SET_FUSE:
    case MessageId::SET_COUNT:
    case MessageId::SET_BOUNCE:
    case MessageId::SET_TARGET:
        counts = worm.block.has_turn != 0;
        break;
    default:
        break;
    }

    if (!counts) {
        return;
    }

    touch_handle(delivery.context(), worm.block.handle_slot);
    worm.block.idle_ticks = 0;
    key_pressed(worm, delivery);
    // The aim display and the name tag fade out.
    WormShown& shown = worm.shown;
    aim_toward(shown, 0);
    tag_toward(shown, 0);

    // A movement key's worm is looked at: the keys from 30 up to 37 (no
    // message below 30 comes here).
    if (id <= MessageId::BACKFLIP) {
        record_worm_focus(delivery.context(), worm);
    }
}

// Message WEAPON_USED: the worm used the Select Worm: its aim display and name tag
// show whole at once.
void weapon_used(Worm& worm, const Message& message, const MatchState& match) {
    const auto used = decode<WeaponUsed>(message);
    if (used.team != static_cast<std::int32_t>(worm.block.team) ||
        used.worm != static_cast<std::int32_t>(worm.block.slot)) {
        return;
    }

    // WA.exe reads the weapon's definition unchecked.
    if (std::to_underlying(used.weapon) < 0 ||
        std::to_underlying(used.weapon) >= static_cast<std::int32_t>(WEAPON_COUNT)) {
        return;
    }

    const WeaponDef& weapon = weapon_def(match.setup, used.weapon);
    if (weapon.aim_style == AimStyle::IN_PLACE && in_place_type(weapon) == InPlaceType::SELECT_WORM) {
        show_all(worm.shown, math::Fixed::ONE_RAW);
    }
}

// Message FRAME: the frame, then the turn's activity is dropped once the worm
// no longer keeps a weapon out, and a team flag draws a random number.
void frame(Worm& worm, MatchDelivery& delivery) {
    release_own_sound(delivery);  // the object's shared message first
    if (!worm_frame(worm, delivery)) {
        return;
    }

    MatchState& match = delivery.context();

    if (!keeps_weapon_out(state_of(worm))) {
        WormRecord& record = record_of(match, worm);
        if (record.turn_running != 0 && worm.block.rope_flying == 0 && worm.block.repeat_count == 0) {
            record.turn_running = 0;
        }
    }

    if ((team_record(match, worm.block.team).flags & 4) != 0 &&
        match.settings.rules().flagged_team_draws_each_frame()) {
        draw_team_random(match, worm.block.team);
    }
}

// Message JUMP: the jump key: from standing, the jump's wind-up; pressed
// again during it, a jump backwards; on a rope, a bungee, a parachute or
// a jet pack, the worm lets go.
void jump_key(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    WormBlock& block = worm.block;
    EntityBlock& entity = worm.entity.block;
    const WormState state = worm_state_of(entity);
    if ((block.cannot_walk != 0 && entity.projectile_physics == 0) &&
        (!settings.rules().jump_key_works_jet_pack_and_parachute() ||
         (state != WormState::JET_PACK && state != WormState::PARACHUTE))) {
        return;
    }

    switch (state) {
    case WormState::IDLE:
    case WormState::WALKING:
    case WormState::AIMING:
    case WormState::STUCK:
    case WormState::IDLE_BLOCKED:
        block.jump_direction = 1;
        block.backflip = 0;
        set_state(worm, WormState::JUMP_WIND_UP, delivery);
        return;
    case WormState::KNOCKED:
        jump_while_flung(worm, delivery);
        return;
    case WormState::JUMP_WIND_UP:
        block.jump_direction = -1;
        return;
    case WormState::JET_PACK:
        block.fall_damage = settings.fall_damage;
        restart_voice(worm, delivery, ids::EffectSample::JET_PACK_FINISH, UNIT_SOUND, WORM_VOICE_PRIORITY);
        entity.speed_x = {};

        if (!settings.jet_pack_release_stands && physically_active(entity)) {
            set_state(worm, WormState::FALLING, delivery);
        } else {
            set_state(worm, WormState::IDLE, delivery);
        }

        return;
    case WormState::NINJA_ROPE: {
        block.fall_damage = settings.fall_damage;
        // The angle the worm swung at when the key came: the knock
        // resets it.
        const std::int32_t centered = static_cast<std::uint16_t>(entity.angle + 0x8000);
        set_state(worm, WormState::KNOCKED, delivery);
        block.rope_angle = centered < 0x6666 ? 0x6666 : centered > 0x9999 ? 0x9999 : centered;
        return;
    }
    case WormState::BUNGEE:
        block.fall_damage = settings.fall_damage;
        impulse(delivery, delivery.self(), 0, block.bungee_stretch, 0);
        set_state(worm, WormState::KNOCKED, delivery);
        return;
    case WormState::PARACHUTE:
        block.fall_damage = settings.fall_damage;
        set_state(worm, physically_active(entity) ? WormState::FALLING : WormState::IDLE, delivery);
        return;
    default:
        return;
    }
}

// Message BACKFLIP: the backspace jump; pressed again during the wind-up, a
// backflip.
void backspace_key(Worm& worm, MatchDelivery& delivery) {
    WormBlock& block = worm.block;
    if (block.cannot_walk != 0) {
        return;
    }

    const WormState state = state_of(worm);
    if (state == WormState::JUMP_WIND_UP && block.jump_direction == 0) {
        block.backflip = 1;
    }

    switch (state) {
    case WormState::IDLE:
    case WormState::WALKING:
    case WormState::AIMING:
    case WormState::STUCK:
    case WormState::IDLE_BLOCKED:
        set_state(worm, WormState::JUMP_WIND_UP, delivery);
        block.jump_direction = 0;
        block.backflip = 0;
        return;
    default:
        return;
    }
}

}  // namespace

void receive(Worm& worm, const Message& message, MatchDelivery& delivery) {
    const MessageId id = message.id;
    switch (id) {
    case MessageId::PRE_PHYSICS:
        worm_pre_physics(worm, delivery);
        return;
    case MessageId::FRAME:
        frame(worm, delivery);
        return;
    case MessageId::RENDER:
        // Drawing.
        return;
    case MessageId::PRESENTATION:
        present_worm(worm, delivery);
        return;
    case MessageId::WALK_LEFT:
        front_tables(worm, id, message, delivery);
        worm.block.left_held = 1;
        return;
    case MessageId::WALK_RIGHT:
        front_tables(worm, id, message, delivery);
        worm.block.right_held = 1;
        return;
    case MessageId::AIM_UP:
        front_tables(worm, id, message, delivery);
        worm.block.up_held = 1;
        return;
    case MessageId::AIM_DOWN:
        front_tables(worm, id, message, delivery);
        worm.block.down_held = 1;
        return;
    case MessageId::FACE_LEFT:
        front_tables(worm, id, message, delivery);
        worm.block.facing = -1;
        return;
    case MessageId::FACE_RIGHT:
        front_tables(worm, id, message, delivery);
        worm.block.facing = 1;
        return;
    case MessageId::JUMP:
        front_tables(worm, id, message, delivery);
        jump_key(worm, delivery);
        return;
    case MessageId::BACKFLIP:
        front_tables(worm, id, message, delivery);
        backspace_key(worm, delivery);
        return;
    case MessageId::LOCK_FACING:
        worm.block.facing_locked = 1;
        return;
    case MessageId::EXPLOSION:
    case MessageId::EXPLOSION_WARNING:
        hit_by_explosion(worm, message, delivery, worm.entity.block.x, worm.entity.block.y);
        return;
    case MessageId::PUSH:
        struck(worm, message, delivery, worm.entity.block.x, worm.entity.block.y);
        return;
    case MessageId::FIRE:
    case MessageId::FIRE_RELEASED:
    case MessageId::SET_FUSE:
    case MessageId::SET_COUNT:
    case MessageId::SET_BOUNCE:
    case MessageId::SET_TARGET:
    case MessageId::SELECT_WEAPON:
        front_tables(worm, id, message, delivery);
        receive_weapon_message(worm, message, delivery);
        return;
    case MessageId::TARGET_SCAN:
        probe_target(worm, decode<TargetScan>(message), delivery);
        return;
    case MessageId::WEAPON_USED:
        weapon_used(worm, message, delivery.context());
        return;
    default:
        if (receive_turn_message(worm, message, delivery)) {
            return;
        }

        // What the worm does not keep goes to
        // what it owns.
        delivery.forward(message);
        return;
    }
}

void worm_pre_physics(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    if (settings.capture_idle_position) {
        const WormState state = state_of(worm);
        if (state == WormState::IDLE || state == WormState::IDLE_BLOCKED) {
            if (!(worm.unhashed.captured > 0 && !settings.early_emulation)) {
                worm.unhashed.idle_x = worm.entity.block.x.raw();
                worm.unhashed.idle_y = worm.entity.block.y.raw();
            }

            worm.unhashed.captured = 0;
        } else if (worm.entity.block.projectile_physics != 0) {
            worm.unhashed.captured = 0;
        }
    }

    // Under the scheme's wind or drag a worm off the bungee feels full
    // gravity, and a flung one the wind field's pull, through the shot's
    // forces in place of its gravity.
    const bool any_wind =
        settings.wind_delivery != WindDelivery::NONE || settings.wind_push != 0 || settings.air_drag != 0;
    if (!any_wind || state_of(worm) == WormState::BUNGEE) {
        return;
    }

    EntityBlock& block = worm.entity.block;
    block.gravity_scale = math::Fixed::from_raw(math::Fixed::ONE_RAW);

    if (block.projectile_physics == 0) {
        return;
    }

    fill_default_forces(match, worm.entity, delivery.self());
    const FieldPull pull = field_pull(match, block, false);
    if (!pull.pulled) {
        match.unported.note("a flung worm at the radial wind field's centre");
        return;
    }

    block.speed_x += math::Fixed::from_raw(pull.x);
    block.speed_y += math::Fixed::from_raw(pull.y);
    block.gravity_scale = {};
    const std::int32_t scale = block.speed_scale.raw();
    const auto scaled = [&](math::Fixed speed) {
        const std::int64_t product = static_cast<std::int64_t>(speed.raw()) * scale;
        return math::Fixed::from_raw(
            static_cast<std::int32_t>(settings.early_emulation ? product >> 16 : product / math::Fixed::ONE_RAW));
    };
    block.speed_x = scaled(block.speed_x);
    block.speed_y = scaled(block.speed_y);
}

}  // namespace wh::sim
