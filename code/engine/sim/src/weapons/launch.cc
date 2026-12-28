// SPDX-License-Identifier: GPL-3.0-or-later
#include <weapons/launch.hh>

#include <manager/lines.hh>
#include <manager/manager_sound.hh>
#include <match/camera.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <objects/fire.hh>
#include <objects/mine.hh>
#include <objects/timed_charge.hh>
#include <teams/team_records.hh>
#include <turn/immediate_shots.hh>
#include <weapons/air_strike.hh>
#include <weapons/arrow.hh>
#include <weapons/baseball_bat.hh>
#include <weapons/dragon_ball.hh>
#include <weapons/gunfire.hh>
#include <weapons/prod.hh>
#include <weapons/projectile.hh>
#include <weapons/weapon_settings.hh>
#include <world/entity_sound.hh>
#include <world/girder.hh>
#include <worms/worm.hh>
#include <worms/worm_sound.hh>
#include <worms/worm_teleport.hh>
#include <worms/worm_tools.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/messages/earthquake.hh>
#include <wh/sim/messages/flash.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/poisoned.hh>
#include <wh/sim/messages/rain.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/messages/water_rise.hh>

namespace wh::sim {

namespace {

// A mine a worm sets down, under the projectiles' launcher: its settings the
// eight words of the weapon's launch settings, its start the launch's eleven;
// it stays where it is set down and is never a dud.
void lay_mine(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch) {
    MatchState& match = delivery.context();
    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    if (owner == NO_OBJECT) {
        match.unported.note("a mine without its launcher");
        return;
    }

    const MineLaunch start{
        .team = launch.team,
        .worm = launch.worm,
        .x = launch.x,
        .y = launch.y,
        .speed_x = launch.speed_x,
        .speed_y = launch.speed_y,
        .shot = {launch.target_x.raw(), launch.target_y.raw(), launch.cycle, launch.bounce, launch.fuse_ms}};
    construct_mine(delivery, owner, weapon_settings<PlacedMineSettings>(weapon).mine, start, false, true);
}

constexpr std::int32_t GIRDER_SOUND_PRIORITY = 3;

// The girder of the worm's target handle lands on the target (a handle of 0
// lands nothing); the worm's record counts it (3 more turn seconds, 10 more
// teleports).
// Its sound is heard at the target, priority 3: GIRDER_IMPACT, or by the
// rules CRATE_POP for a handle of 0. The camera's look at it is drawing.
void lay_girder(MatchDelivery& delivery, Worm& worm) {
    MatchState& match = delivery.context();
    const WormBlock& block = worm.block;
    const bool lands = block.target_handle != 0;
    queue_sound_at_point(delivery, math::Fixed::from_raw(block.target_x), math::Fixed::from_raw(block.target_y),
                         lands || !match.settings.rules().handleless_girder_pops() ? ids::EffectSample::GIRDER_IMPACT
                                                                                   : ids::EffectSample::CRATE_POP,
                         GIRDER_SOUND_PRIORITY);

    if (!lands) {
        return;
    }

    place_girder(delivery, block.target_handle, block.target_x >> 16, block.target_y >> 16);
    WormRecord& record = record_of(match, worm);
    record.turn_seconds = math::wrapping_add(record.turn_seconds, 3);
    record.teleports = math::wrapping_add(record.teleports, 10);
}

// The Freeze: the manager hears message SWIM for the team, which its worm
// takes, and the record counts 14.
void freeze(MatchDelivery& delivery, const Worm& worm) {
    send_registered(delivery, 0, RegistryKind::MANAGER, Swim{.team = static_cast<std::int32_t>(worm.block.team)}, 4);
    WormRecord& record = record_of(delivery.context(), worm);
    record.turn_seconds = math::wrapping_add(record.turn_seconds, 14);
}

// The Earthquake: the manager hears message EARTHQUAKE for eight seconds, with the
// worm's team. The manager tells the event when it takes it, as it does for
// the scheme's own earthquakes.
constexpr std::int32_t EARTHQUAKE_SECONDS = 8;

void earthquake(MatchDelivery& delivery, const Worm& worm) {
    const Payload words =
        encode(Earthquake{.seconds = EARTHQUAKE_SECONDS, .active_team = static_cast<std::int32_t>(worm.block.team)});
    send_registered(delivery, 0, RegistryKind::MANAGER, message(delivery, MessageId::EARTHQUAKE, words, PAYLOAD_SIZE));
}

// The Scales of Justice: the manager shares the health out (message
// 94), then the worm's team says reaction 1739 (trigger -21).
constexpr std::int32_t SCALES_TRIGGER = -21;

void scales(MatchDelivery& delivery, const Worm& worm) {
    send_registered(delivery, 0, RegistryKind::MANAGER, message(delivery, MessageId::SCALES_OF_JUSTICE, {}, 0));
    say_reaction(delivery, SCALES_TRIGGER, MATCH_LINE, worm.block.name_text, SCALES_LIST);
}

// The Nuclear Bomb's water rise and flash: eight seconds each.
constexpr std::int32_t NUCLEAR_SECONDS = 8;
constexpr std::int32_t NUCLEAR_POISON_BIT = 2;
constexpr std::int32_t NUKE_FLASH_PRIORITY = 5;

// The effect's start: unless the worm's ACTION
// slot holds a sound, the Flame Thrower's line (its VOICE slot) and its
// loop (ACTION) start.
void flame_sounds(const Worm& worm, MatchDelivery& delivery) {
    restart_voice(worm, delivery, ids::EffectSample::FLAME_THROWER_ATTACK, UNIT_SOUND, WORM_VOICE_PRIORITY,
                  worm_slot(delivery.self(), WormSound::ACTION));
    restart_action(worm, delivery, ids::EffectSample::FLAME_THROWER_LOOP, true, true);
}

// The Armageddon's rain: a hundred of the weapon, one each 166 ms; by the
// rules, or from a worm still firing, the camera looks at the map's
// middle.
constexpr std::int32_t ARMAGEDDON_COUNT = 100;
constexpr std::int32_t ARMAGEDDON_INTERVAL_MS = 166;

void armageddon(MatchDelivery& delivery, const Worm& worm) {
    MatchState& match = delivery.context();
    send_registered(delivery, 0, RegistryKind::MANAGER,
                    Rain{.count = ARMAGEDDON_COUNT,
                         .interval_ms = ARMAGEDDON_INTERVAL_MS,
                         .weapon = weapon_kind(worm.block.weapon),
                         .parameter = static_cast<std::int32_t>(worm.block.team)});

    if (!match.settings.rules().armageddon_camera_only_while_firing() || state_of(worm) == WormState::FIRING) {
        set_focus(match, half_of_pixels(match.setup.map_width), half_of_pixels(match.setup.map_height));
    }
}

// A worm on a rope, a jet pack, a bungee or a parachute sets the Nuclear
// Bomb off at once; any other settles first, and its state's entry sets it
// off.
void nuclear_bomb(MatchDelivery& delivery, const WeaponDef& weapon, Worm& worm) {
    if (keeps_weapon_control(state_of(worm))) {
        detonate_nuclear_bomb(delivery, weapon, static_cast<std::int32_t>(worm.block.team));
    } else {
        set_state(worm, WormState::SETTLING, delivery);
    }
}

}  // namespace

void detonate_nuclear_bomb(MatchDelivery& delivery, const WeaponDef& weapon, std::int32_t team) {
    const NuclearTestSettings nuclear = weapon_settings<NuclearTestSettings>(weapon);
    send_registered(delivery, 0, RegistryKind::MANAGER,
                    WaterRise{.pixels = nuclear.water_rise, .seconds = NUCLEAR_SECONDS});
    send_registered(delivery, 0, RegistryKind::MANAGER, Flash{.seconds = NUCLEAR_SECONDS});
    queue_screen_sound(delivery, ids::EffectSample::INDIAN_ANTHEM);  // Priority 8
    send_registered(delivery, 0, RegistryKind::MANAGER,
                    Poisoned{.amount = nuclear.poison, .bit = NUCLEAR_POISON_BIT, .source_team = team});
    queue_screen_sound(delivery, ids::EffectSample::NUKE_FLASH, NUKE_FLASH_PRIORITY);
}

void launch_shot(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch) {
    MatchState& match = delivery.context();
    const ImmediateShotScope shot(match, weapon.ends_turn != 0 ? launch.team : 0, launch.worm);

    switch (weapon.aim_style) {
    case AimStyle::AIMED:
        if (weapon.options < 1 || weapon.options > 4) {
            return;
        }

        if (firing_mode(weapon) == FiringMode::CHARGED) {
            launch_projectile(delivery, weapon, launch);
            return;
        }

        if (firing_mode(weapon) == FiringMode::GUNFIRE) {
            fire_gun(delivery, weapon, launch);
            return;
        }

        if (firing_mode(weapon) == FiringMode::FIXED_SPEED) {
            shoot_arrow(delivery, weapon, launch);
            return;
        }

        // FiringMode::STREAM, the only one left.
        flame_sounds(match.objects.get<Worm>(delivery.self()), delivery);
        throw_flame(delivery, weapon, launch);
        return;
    case AimStyle::PLACED:
        if (weapon.options < 1 || weapon.options > 3) {
            return;
        }

        if (placing_mode(weapon) == PlacingMode::SET_DOWN) {
            lay_mine(delivery, weapon, launch);
            return;
        }

        if (placing_mode(weapon) == PlacingMode::DROPPED) {
            launch_projectile(delivery, weapon, launch);
            return;
        }

        // PlacingMode::TIMED_CHARGE, the only one left.
        construct_timed_charge(match, weapon_settings<PlacedChargeSettings>(weapon).charge, launch);
        return;
    case AimStyle::TARGETED:
        launch_air_strike(delivery, weapon, launch);
        return;
    case AimStyle::IN_PLACE:
        switch (in_place_type(weapon)) {
        case InPlaceType::FIRE_PUNCH:
            set_state(match.objects.get<Worm>(delivery.self()), WormState::FIRE_PUNCH, delivery);
            break;
        case InPlaceType::NINJA_ROPE:
            // As a message to the worm, as the other states.
            set_state(match.objects.get<Worm>(delivery.self()), WormState::SHOOTING_ROPE, delivery);
            break;
        case InPlaceType::TELEPORT:
            teleport(match.objects.get<Worm>(delivery.self()), delivery);
            break;
        case InPlaceType::SURRENDER:
            surrender(match.objects.get<Worm>(delivery.self()), delivery);
            break;
        case InPlaceType::SKIP_GO:
            skip_go(match.objects.get<Worm>(delivery.self()), delivery);
            break;
        case InPlaceType::UTILITY:
            use_utility(match.objects.get<Worm>(delivery.self()), weapon, match);
            break;
        case InPlaceType::KAMIKAZE:
            set_state(match.objects.get<Worm>(delivery.self()), WormState::KAMIKAZE, delivery);
            break;
        case InPlaceType::SUICIDE_BOMBER:
            set_state(match.objects.get<Worm>(delivery.self()), WormState::SUICIDE_BOMBER, delivery);
            break;
        case InPlaceType::PNEUMATIC_DRILL:
            set_state(match.objects.get<Worm>(delivery.self()), WormState::PNEUMATIC_DRILL, delivery);
            break;
        case InPlaceType::FREEZE:
            freeze(delivery, match.objects.get<Worm>(delivery.self()));
            break;
        case InPlaceType::JET_PACK:
            // The worm takes the jet pack: it enters state JET_PACK.
            set_state(match.objects.get<Worm>(delivery.self()), WormState::JET_PACK, delivery);
            break;
        case InPlaceType::BLOW_TORCH:
            set_state(match.objects.get<Worm>(delivery.self()), WormState::BLOW_TORCH, delivery);
            break;
        case InPlaceType::AXE:
            set_state(match.objects.get<Worm>(delivery.self()), WormState::AXE, delivery);
            break;
        case InPlaceType::GIRDER:
            lay_girder(delivery, match.objects.get<Worm>(delivery.self()));
            break;
        case InPlaceType::BASEBALL_BAT:
            swing_bat(delivery, weapon, launch);
            break;
        case InPlaceType::PROD:
            prod(delivery, weapon, launch);
            break;
        case InPlaceType::DRAGON_BALL:
            throw_dragon_ball(delivery, weapon, launch);
            break;
        case InPlaceType::NUCLEAR_BOMB:
            nuclear_bomb(delivery, weapon, match.objects.get<Worm>(delivery.self()));
            break;
        case InPlaceType::ARMAGEDDON:
            armageddon(delivery, match.objects.get<Worm>(delivery.self()));
            break;
        case InPlaceType::EARTH_QUAKE:
            earthquake(delivery, match.objects.get<Worm>(delivery.self()));
            break;
        case InPlaceType::SCALES:
            scales(delivery, match.objects.get<Worm>(delivery.self()));
            break;
        case InPlaceType::BUNGEE:
        case InPlaceType::PARACHUTE:
        case InPlaceType::SELECT_WORM:
        default:
            // The bungee and the parachute are the worm's own states, entered
            // before the shot; Select Worm acts on its own message. A type
            // outside 1..24 does nothing.
            break;
        }

        return;
    default:
        return;
    }
}

}  // namespace wh::sim
