// SPDX-License-Identifier: GPL-3.0-or-later
// The weapons' built-in definitions: each kind's fields, and its settings as
// the kind reads them (weapons/weapon_settings.hh). Most weapons start from
// common_values() and most shots from ordinary_shot(); a field left out is 0.
#include <setup/weapon_defaults.hh>

#include <weapons/homing_shot.hh>
#include <weapons/projectile.hh>
#include <weapons/projectile_sound.hh>
#include <weapons/walking_shot.hh>
#include <weapons/weapon_settings.hh>

#include <wh/ids/sound_ids.hh>
#include <wh/ids/sprite_ids.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/state/air_strike.hh>
#include <wh/sim/state/mine.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/shot_looks.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::sim::setup::weapon_defaults {

namespace {

using ids::EffectSample;
using ids::Sprite;

template <typename T>
[[nodiscard]] constexpr T pick(bool when, T if_true, T if_false) {
    return when ? if_true : if_false;
}

[[nodiscard]] constexpr std::int32_t sprite(Sprite id) { return std::to_underlying(id); }

[[nodiscard]] constexpr std::int32_t sound(EffectSample sample) { return table_sound_id(sample); }

[[nodiscard]] constexpr std::int32_t looping(EffectSample sample) { return looping_sound_id(sample); }

// What most weapons share: defined, one shot a turn, a retreat after it, the
// turn's shooting over, any number of them in a crate draw, one to a crate.
void common_values(WeaponDef& weapon) {
    weapon.defined = 1;
    weapon.shot_limit = 1;
    weapon.starts_retreat = 1;
    weapon.ends_turn = 1;
    weapon.drop_weight = -1;
    weapon.crate_payload = 1;
    weapon.unknown_1 = 100;
}

// What most shots share: a full push, full speed and gravity, and a
// trail and bubbles at their usual size and rate.
[[nodiscard]] constexpr ShotConfig ordinary_shot() {
    ShotConfig shot{};
    shot.explosion_push_percent = 100;
    shot.trail_scale = 100;
    shot.bubble_rate = 50;
    shot.speed_percent = 100;
    shot.gravity_percent = 100;
    return shot;
}

// The ninja rope's options, a byte each, the swing mode third.
struct RopeOptions {
    std::uint8_t unknown_1 = 0;
    std::uint8_t unknown_2 = 0;
    std::uint8_t swing_mode = 0;
};

[[nodiscard]] constexpr std::int32_t rope_options(const RopeOptions& options) {
    return options.unknown_1 | options.unknown_2 << 8 | options.swing_mode << 16;
}

void none(WeaponDef& weapon, const Choices& /*choose*/) {
    weapon.crate_payload = 1;
    weapon.starts_retreat = 1;
}

void bazooka(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 1;
    weapon.type = std::to_underlying(AimedType::BAZOOKA);
    weapon.kept = 1;
    weapon.aim_style = AimStyle::AIMED;
    LaunchSettings settings{};
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.shape = 2;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.hits = 0x2187EU;
    settings.shots.first_shot.explosion_size = 50;
    settings.shots.first_shot.sprite = sprite(Sprite::MISSILE);
    settings.shots.first_shot.spin_mode = 2;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.trail_rate = 50;
    settings.shots.first_shot.wind_percent = 100;
    settings.shots.first_shot.fuse_ms = 9000;
    settings.shots.first_shot.flight = Flight::BALLISTIC;
    settings.shots.first_shot.extra_layers = 0x400000U;
    settings.shots.first_shot.bounce_percent = 1;
    settings.shots.first_shot.bounce_directions = 0x8U;
    set_weapon_settings(weapon, settings);
    weapon.unknown_2 = 100;
}

void homing_missile(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 1;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = pick(choose.missile_and_mortar_own_types, std::to_underlying(AimedType::HOMING_MISSILE),
                       std::to_underlying(AimedType::HOMING_PIGEON));
    LaunchSettings settings{};
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.hits = 0x2187EU;
    settings.shots.first_shot.explosion_size = 50;
    settings.shots.first_shot.sprite = sprite(Sprite::HMISSIL2);
    settings.shots.first_shot.spin_mode = 1;
    settings.shots.first_shot.fuse_ms = 10000;
    settings.shots.first_shot.flight = Flight::HOMING;
    set_homing_look(settings.shots.first_shot, {.sprite = sprite(Sprite::HMISSIL1), .spin = 2});
    set_second_trail(settings.shots.first_shot,
                     {.kind = sprite(Sprite::HEXHAUST), .rate = 50, .scale = 100, .bubble_rate = 50});
    set_homing(settings.shots.first_shot, {.homing = Homing::STRAIGHT, .delay_ms = 500, .left_ms = 4500});
    settings.shots.shape = 2;
    set_weapon_settings(weapon, settings);
    weapon.unknown_2 = 100;
}

void mortar(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 1;
    weapon.kept = 1;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = pick(choose.missile_and_mortar_own_types, std::to_underlying(AimedType::MORTAR),
                       std::to_underlying(AimedType::BAZOOKA));
    LaunchSettings settings{};
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.fixed_power_percent = 100;
    settings.shots.shape = 2;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.hits = 0x2187EU;
    settings.shots.first_shot.explosion_size = 30;
    settings.shots.first_shot.sprite = sprite(Sprite::MORTAR);
    settings.shots.first_shot.spin_mode = 2;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.trail_rate = 50;
    settings.shots.first_shot.fuse_ms = 9000;
    settings.shots.first_shot.flight = Flight::BALLISTIC;
    settings.shots.first_shot.extra_layers = 0x400000U;
    settings.shots.first_shot.bounce_percent = 1;
    settings.shots.first_shot.bounce_directions = 0x8U;
    settings.shots.fragments[fragment::KIND] = std::to_underlying(Fragments::SECOND_SHOTS);
    settings.shots.fragments[fragment::COUNT] = 5;
    settings.shots.fragments[fragment::DEGREES] = -1;
    settings.shots.fragments[fragment::TURN_DEGREES] = 45;
    settings.shots.fragments[fragment::SPEED_PERCENT] = 30;
    settings.shots.fragments[fragment::SPEED_SPREAD_PERCENT] = 30;
    settings.shots.second_shot = ordinary_shot();
    settings.shots.second_shot.hits = 0x2183EU;
    settings.shots.second_shot.explosion_size = 30;
    settings.shots.second_shot.cycle_length = 1;
    settings.shots.second_shot.sprite = sprite(Sprite::CLUSTLET);
    settings.shots.second_shot.spin_mode = 2;
    settings.shots.second_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.second_shot.trail_rate = 20;
    settings.shots.second_shot.fuse_ms = 9000;
    settings.shots.second_shot.flight = Flight::BALLISTIC;
    settings.shots.second_shot.extra_layers = 0x400000U;
    settings.shots.second_shot.bounce_percent = 1;
    settings.shots.second_shot.bounce_directions = 0x8U;
    set_weapon_settings(weapon, settings);
    weapon.unknown_2 = 100;
}

void homing_pigeon(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 1;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::HOMING_PIGEON);
    LaunchSettings settings{};
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.fixed_power_percent = 33;
    settings.shots.fragments[fragment::SOUND] = sound(EffectSample::PIGEON_COO);
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.hits = 0x42187EU;
    settings.shots.first_shot.explosion_size = 75;
    settings.shots.first_shot.sprite = sprite(Sprite::PIGEONR0);
    settings.shots.first_shot.spin_mode = 3;
    settings.shots.first_shot.fuse_ms = 10000;
    settings.shots.first_shot.flight = Flight::HOMING;
    set_homing_look(settings.shots.first_shot, {.sprite = sprite(Sprite::PIGEONR0), .spin = 3});
    set_second_trail(settings.shots.first_shot,
                     {.kind = sprite(Sprite::FEATHER), .rate = 10, .scale = 20, .bubble_rate = 50});
    set_homing(settings.shots.first_shot, {.homing = Homing::AROUND_LAND, .delay_ms = 500, .left_ms = 4500});
    settings.shots.shape = 2;
    set_weapon_settings(weapon, settings);
    weapon.unknown_2 = 100;
}

void sheep_launcher(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 1;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::SHEEP_LAUNCHER);
    LaunchSettings settings{};
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.shape = 2;
    settings.shots.fixed_power_percent = 50;
    settings.shots.fragments[fragment::SOUND] = sound(EffectSample::SHEEP_BAA);
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_push_percent = 0;
    settings.shots.first_shot.hits = 0x2187EU;
    settings.shots.first_shot.sprite = sprite(Sprite::SHEEPLAU);
    settings.shots.first_shot.spin_mode = 2;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.trail_rate = 50;
    settings.shots.first_shot.fuse_ms = 20000;
    settings.shots.first_shot.detonation = Detonation::EXPLODES;
    settings.shots.first_shot.flight = pick(choose.sheep_launcher_flight_changed, Flight::UNKNOWN_5, Flight::BALLISTIC);
    settings.shots.first_shot.extra_layers = 0x400000U;
    settings.shots.first_shot.bounce_percent = 1;
    settings.shots.first_shot.bounce_directions = 0x8U;
    settings.shots.fragments[fragment::COUNT] = 1;
    settings.shots.fragments[fragment::KIND] =
        pick(choose.sheep_launcher_flight_changed, std::to_underlying(Fragments::UNKNOWN_3),
             std::to_underlying(Fragments::SECOND_SHOTS));
    settings.shots.second_shot = ordinary_shot();
    settings.shots.second_shot.explosion_size = 75;
    settings.shots.second_shot.cycle_length = 1;
    settings.shots.second_shot.sprite = sprite(Sprite::LSHPWLK);
    settings.shots.second_shot.spin_mode = 6;
    settings.shots.second_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.second_shot.fuse_shown_ms = 5000;
    settings.shots.second_shot.fuse_ms = 10000;
    settings.shots.second_shot.detonation = Detonation::EXPLODES;
    settings.shots.second_shot.flight = Flight::WALKING;
    settings.shots.second_shot.extra_layers = 0x42187EU;
    set_walk_lift(settings.shots.second_shot, -10);
    set_flying_layers(settings.shots.second_shot, 0x42187EU);
    set_walk_speed_percent(settings.shots.second_shot, 100);
    set_climb_pixels(settings.shots.second_shot, 4);
    set_stuck_jump(settings.shots.second_shot, {.degrees = 25, .power = 100, .sound = sound(EffectSample::SHEEP_BAA)});
    set_weapon_settings(weapon, settings);
}

void grenade(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 2;
    weapon.kept = 1;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::THROWN);
    LaunchSettings settings{};
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_size = 50;
    settings.shots.first_shot.sprite = sprite(Sprite::GRENADE);
    settings.shots.first_shot.spin_mode = 1;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.flight = Flight::BALLISTIC;
    settings.shots.first_shot.extra_layers = pick(choose.older_control_rules, 0x42185EU, 0x42187EU);
    settings.shots.first_shot.friction_percent = 100;
    settings.shots.first_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.first_shot, sound(EffectSample::GRENADE_IMPACT));
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.fuse_ticks = 1;
    settings.shots.shape = 2;
    set_weapon_settings(weapon, settings);
    weapon.unknown_2 = 70;
}

void cluster_bomb(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 2;
    weapon.kept = 1;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::THROWN);
    LaunchSettings settings{};
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_size = 30;
    settings.shots.first_shot.sprite = sprite(Sprite::CLUSTER);
    settings.shots.first_shot.spin_mode = 1;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.flight = Flight::BALLISTIC;
    settings.shots.first_shot.extra_layers = pick(choose.older_control_rules, 0x42185EU, 0x42187EU);
    settings.shots.first_shot.friction_percent = 100;
    settings.shots.first_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.first_shot, sound(EffectSample::GRENADE_IMPACT));
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.fuse_ticks = 1;
    settings.shots.fragments[fragment::KIND] = std::to_underlying(Fragments::SECOND_SHOTS);
    settings.shots.fragments[fragment::COUNT] = 5;
    settings.shots.fragments[fragment::TURN_DEGREES] = 45;
    settings.shots.shape = 2;
    settings.shots.fragments[fragment::SPEED_PERCENT] = 30;
    settings.shots.fragments[fragment::SPEED_SPREAD_PERCENT] = 30;
    settings.shots.second_shot = ordinary_shot();
    settings.shots.second_shot.hits = 0x2187EU;
    settings.shots.second_shot.explosion_size = 30;
    settings.shots.second_shot.cycle_length = 1;
    settings.shots.second_shot.sprite = sprite(Sprite::CLUSTLET);
    settings.shots.second_shot.spin_mode = 1;
    settings.shots.second_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.second_shot.trail_rate = 20;
    settings.shots.second_shot.fuse_ms = 9000;
    settings.shots.second_shot.flight = Flight::BALLISTIC;
    settings.shots.second_shot.extra_layers = pick(choose.older_control_rules, 0x42185EU, 0x42187EU);
    settings.shots.second_shot.friction_percent = 100;
    settings.shots.second_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.second_shot, sound(EffectSample::GRENADE_IMPACT));
    set_weapon_settings(weapon, settings);
    weapon.unknown_1 = 25;
    weapon.unknown_2 = 70;
}

void banana_bomb(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 2;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::THROWN);
    LaunchSettings settings{};
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.fuse_ticks = 1;
    settings.shots.shape = 2;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_size = 75;
    settings.shots.first_shot.sprite = sprite(Sprite::BANANA);
    settings.shots.first_shot.spin_mode = 1;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.flight = Flight::BALLISTIC;
    settings.shots.first_shot.extra_layers = pick(choose.older_control_rules, 0x42185EU, 0x42187EU);
    settings.shots.first_shot.bounce_percent = 60;
    settings.shots.first_shot.friction_percent = 100;
    settings.shots.first_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.first_shot, sound(EffectSample::BANANA_IMPACT));
    settings.shots.fragments[fragment::KIND] = std::to_underlying(Fragments::SECOND_SHOTS);
    settings.shots.fragments[fragment::COUNT] = 5;
    settings.shots.fragments[fragment::SPEED_PERCENT] = 35;
    settings.shots.fragments[fragment::SPEED_SPREAD_PERCENT] = 30;
    settings.shots.fragments[fragment::TURN_DEGREES] = 45;
    settings.shots.second_shot = ordinary_shot();
    settings.shots.second_shot.hits = 0x2187EU;
    settings.shots.second_shot.explosion_size = 75;
    settings.shots.second_shot.cycle_length = 1;
    settings.shots.second_shot.sprite = sprite(Sprite::BANANA);
    settings.shots.second_shot.spin_mode = 1;
    settings.shots.second_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.second_shot.fuse_ms = 9000;
    settings.shots.second_shot.flight = Flight::BALLISTIC;
    settings.shots.second_shot.extra_layers = pick(choose.older_control_rules, 0x42185EU, 0x42187EU);
    settings.shots.second_shot.bounce_percent = 60;
    settings.shots.second_shot.friction_percent = 100;
    settings.shots.second_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.second_shot, sound(EffectSample::BANANA_IMPACT));
    set_weapon_settings(weapon, settings);
    weapon.unknown_1 = 25;
    weapon.unknown_2 = 100;
}

void axe(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 2;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::AXE);
    weapon.options = 50;
}

void earth_quake(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 2;
    weapon.type = std::to_underlying(InPlaceType::EARTH_QUAKE);
    weapon.retreat_time = -1;
    weapon.aim_style = AimStyle::IN_PLACE;
}

void shotgun(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 3;
    weapon.kept = 1;
    weapon.shot_limit = 2;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::SHOTGUN);
    GunSettings settings{};
    settings.mode = std::to_underlying(FiringMode::GUNFIRE);
    settings.burst = 1;
    settings.burst_delay_ms = 500;
    settings.pellets = 1;
    settings.layers = 0x421C7EU;
    settings.push_percent = 100;
    settings.damage = 25;
    settings.blast_kind = BlastKind::SHOTGUN;
    settings.range = choose.gun_range;
    set_weapon_settings(weapon, settings);
    weapon.unknown_1 = 10;
    weapon.unknown_2 = 20;
}

void handgun(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 3;
    weapon.kept = 1;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::HANDGUN);
    GunSettings settings{};
    settings.mode = std::to_underlying(FiringMode::GUNFIRE);
    settings.burst = 3;
    settings.burst_delay_ms = 500;
    settings.wobble_degrees = 5;
    settings.pellets = 1;
    settings.layers = 0x421C7EU;
    settings.push_percent = 100;
    settings.damage = 5;
    settings.blast_kind = BlastKind::HANDGUN;
    settings.range = choose.gun_range;
    set_weapon_settings(weapon, settings);
    weapon.unknown_1 = 10;
    weapon.unknown_2 = 10;
}

void uzi(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 3;
    weapon.kept = 1;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::UZI);
    GunSettings settings{};
    settings.mode = std::to_underlying(FiringMode::GUNFIRE);
    settings.burst = 10;
    settings.wobble_degrees = 5;
    settings.pellets = 1;
    settings.layers = 0x421C7EU;
    settings.push_percent = 200;
    settings.damage = 5;
    settings.blast_kind = BlastKind::UZI;
    settings.range = choose.gun_range;
    set_weapon_settings(weapon, settings);
    weapon.unknown_1 = 10;
    weapon.unknown_2 = 20;
}

void minigun(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 3;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::MINIGUN);
    GunSettings settings{};
    settings.mode = std::to_underlying(FiringMode::GUNFIRE);
    settings.burst = 20;
    settings.range = choose.gun_range;
    settings.wobble_degrees = 20;
    settings.pellets = 1;
    settings.layers = 0x421C7EU;
    settings.push_percent = 200;
    settings.damage = 5;
    settings.blast_kind = BlastKind::MINIGUN;
    set_weapon_settings(weapon, settings);
    weapon.unknown_1 = 10;
    weapon.unknown_2 = 20;
}

void longbow(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 3;
    weapon.kept = 1;
    weapon.shot_limit = 2;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::LONGBOW);
    LaunchSettings settings{};
    settings.shots.shape = 15;
    settings.mode = std::to_underlying(FiringMode::FIXED_SPEED);
    set_weapon_settings(weapon, settings);
    weapon.unknown_2 = 100;
}

void fire_punch(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 4;
    weapon.kept = 1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::FIRE_PUNCH);
    FirePunchSettings settings{};
    settings.damage = 30;
    settings.strength = 60;
    settings.degrees = 30;
    settings.rise = 100;
    set_weapon_settings(weapon, settings);
}

void dragon_ball(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 4;
    weapon.kept = 1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::DRAGON_BALL);
    DragonBallSettings settings{};
    settings.options = sound(EffectSample::DRAGON_BALL_RELEASE);
    settings.hit_sound = sound(EffectSample::DRAGON_BALL_IMPACT);
    settings.sprite = sprite(Sprite::FIREBALL);
    settings.damage = 30;
    settings.strength = 60;
    settings.degrees = 60;
    settings.range_ms = 500;
    set_weapon_settings(weapon, settings);
}

void kamikaze(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 4;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::KAMIKAZE);
    KamikazeSettings settings{};
    settings.flight_ms = 500;
    settings.blast_strength = 50;
    settings.sound = sound(EffectSample::KAMIKAZE_RELEASE);
    settings.damage = 30;
    settings.strength = 120;
    settings.degrees = 30;
    set_weapon_settings(weapon, settings);
}

void suicide_bomber(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 4;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::SUICIDE_BOMBER);
    weapon.options = 5;
    weapon.parameter = 30;
}

void prod(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 4;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::PROD);
    ProdSettings settings{};
    settings.strength = 5;
    settings.degrees = 22;
    set_weapon_settings(weapon, settings);
}

void dynamite(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 5;
    weapon.aim_style = AimStyle::PLACED;
    weapon.retreat_time = 5000;
    LaunchSettings settings{};
    settings.mode = std::to_underlying(PlacingMode::DROPPED);
    settings.shots.fuse_ticks = 1;
    settings.shots.shape = 2;
    settings.shots.fixed_power_percent = 5;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_drop_percent = 20;
    settings.shots.first_shot.explosion_size = 75;
    settings.shots.first_shot.sprite = sprite(Sprite::DYNAMITE);
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.fuse_ms = 5000;
    settings.shots.first_shot.flight_sound = looping(EffectSample::FUSE);
    settings.shots.first_shot.flight = Flight::BALLISTIC;
    settings.shots.first_shot.extra_layers = pick(choose.older_control_rules, 0x42185EU, 0x42187EU);
    settings.shots.first_shot.bounce_percent = 30;
    settings.shots.first_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.first_shot, sound(EffectSample::GRENADE_IMPACT));
    set_weapon_settings(weapon, settings);
    weapon.unknown_1 = 50;
    weapon.unknown_2 = 100;
}

void mine(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 5;
    weapon.retreat_time = 5000;
    weapon.aim_style = AimStyle::PLACED;
    PlacedMineSettings settings{};
    settings.mode = std::to_underlying(PlacingMode::SET_DOWN);
    settings.mine.trigger_radius = 48;
    settings.mine.arm_ms = 5000;
    settings.mine.target_layers = 0x3CU;
    settings.mine.fuse_ms = 3000;
    settings.mine.unknown_1 = 20;
    settings.mine.unknown_2 = 100;
    settings.mine.strength = 50;
    set_weapon_settings(weapon, settings);
    weapon.unknown_1 = 50;
}

void sheep(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 5;
    weapon.aim_style = AimStyle::PLACED;
    LaunchSettings settings{};
    settings.mode = std::to_underlying(PlacingMode::DROPPED);
    settings.shots.shape = 2;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_size = 75;
    settings.shots.first_shot.sprite = sprite(Sprite::SHEEPWLK);
    settings.shots.first_shot.spin_mode = 6;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.fuse_ms = 20000;
    settings.shots.first_shot.detonation = Detonation::EXPLODES;
    settings.shots.first_shot.flight = Flight::WALKING;
    settings.shots.first_shot.extra_layers = 0x42187EU;
    set_walk_lift(settings.shots.first_shot, -10);
    set_flying_layers(settings.shots.first_shot, 0x42187EU);
    set_walk_speed_percent(settings.shots.first_shot, 100);
    set_climb_pixels(settings.shots.first_shot, 4);
    set_stuck_jump(settings.shots.first_shot, {.degrees = 25, .power = 100, .sound = sound(EffectSample::SHEEP_BAA)});
    settings.shots.fixed_power_percent = 5;
    set_weapon_settings(weapon, settings);
}

void super_sheep(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 5;
    weapon.aim_style = AimStyle::PLACED;
    LaunchSettings settings{};
    settings.mode = std::to_underlying(PlacingMode::DROPPED);
    settings.shots.shape = 2;
    settings.shots.fixed_power_percent = 5;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_size = 75;
    settings.shots.first_shot.sprite = sprite(Sprite::SHEEPWLK);
    settings.shots.first_shot.spin_mode = 6;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.fuse_ms = 20000;
    settings.shots.first_shot.detonation = Detonation::EXPLODES;
    settings.shots.first_shot.flight = Flight::WALKING;
    settings.shots.first_shot.extra_layers = 0x42187EU;
    set_walk_lift(settings.shots.first_shot, -10);
    set_walk_sprites(settings.shots.first_shot, {sprite(Sprite::SPSHEEP1), sprite(Sprite::SPSHEEP2)});
    settings.shots.first_shot.take_off_sound = sound(EffectSample::SUPER_SHEEP_RELEASE);
    settings.shots.first_shot.air_sound = looping(EffectSample::SUPER_SHEEP_WHOOSH);
    set_flying_layers(settings.shots.first_shot, 0x42187EU);
    set_walk_speed_percent(settings.shots.first_shot, 100);
    set_climb_pixels(settings.shots.first_shot, 4);
    set_stuck_jump(settings.shots.first_shot, {.degrees = 25, .power = 100, .sound = sound(EffectSample::SHEEP_BAA)});
    set_weapon_settings(weapon, settings);
}

void aqua_sheep(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 5;
    weapon.aim_style = AimStyle::PLACED;
    LaunchSettings settings{};
    settings.mode = std::to_underlying(PlacingMode::DROPPED);
    settings.shots.shape = 2;
    settings.shots.fixed_power_percent = 5;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_size = 75;
    settings.shots.first_shot.sprite = sprite(Sprite::SHEEPWLK);
    settings.shots.first_shot.spin_mode = 6;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.bubble_rate = 200;
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.fuse_ms = 20000;
    settings.shots.first_shot.detonation = Detonation::EXPLODES;
    settings.shots.first_shot.flight = Flight::WALKING;
    settings.shots.first_shot.extra_layers = 0x42187EU;
    set_walk_lift(settings.shots.first_shot, -10);
    set_walk_sprites(settings.shots.first_shot, {sprite(Sprite::AQUASHP1), sprite(Sprite::AQUASHP2)});
    settings.shots.first_shot.take_off_sound = sound(EffectSample::SUPER_SHEEP_RELEASE);
    settings.shots.first_shot.air_sound = looping(EffectSample::SUPER_SHEEP_WHOOSH);
    set_flying_layers(settings.shots.first_shot, 0x2187EU);
    set_walk_speed_percent(settings.shots.first_shot, 100);
    set_climb_pixels(settings.shots.first_shot, 4);
    set_stuck_jump(settings.shots.first_shot, {.degrees = 25, .power = 100, .sound = sound(EffectSample::SHEEP_BAA)});
    set_weapon_settings(weapon, settings);
}

void mole_bomb(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 5;
    weapon.aim_style = AimStyle::PLACED;
    LaunchSettings settings{};
    settings.mode = std::to_underlying(PlacingMode::DROPPED);
    settings.shots.shape = 2;
    settings.shots.fixed_power_percent = 5;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.sprite = sprite(Sprite::MOLEWALK);
    settings.shots.first_shot.spin_mode = 6;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.fuse_ms = 10000;
    settings.shots.first_shot.flight_sound = looping(EffectSample::MOLE_BOMB_WALK_LOOP);
    settings.shots.first_shot.detonation = Detonation::EXPLODES;
    settings.shots.first_shot.flight = Flight::WALKING;
    settings.shots.first_shot.extra_layers = 0x42187EU;
    set_walk_lift(settings.shots.first_shot, -4);
    set_flying_layers(settings.shots.first_shot, 0x42187EU);
    set_walk_speed_percent(settings.shots.first_shot, 50);
    set_climb_pixels(settings.shots.first_shot, 8);
    set_stuck_jump(settings.shots.first_shot,
                   {.degrees = 15, .power = 75, .sound = sound(EffectSample::MOLE_BOMB_SQUEAK)});
    settings.shots.fragments[fragment::KIND] = std::to_underlying(Fragments::SECOND_SHOTS);
    settings.shots.fragments[fragment::COUNT] = 1;
    settings.shots.second_shot = ordinary_shot();
    settings.shots.second_shot.hits = 0x2187CU;
    settings.shots.second_shot.explosion_size = 30;
    settings.shots.second_shot.cycle_length = 1;
    settings.shots.second_shot.sprite = sprite(Sprite::LSHPWLK);
    settings.shots.second_shot.spin_mode = 6;
    settings.shots.second_shot.trail_kind = sprite(Sprite::KAMISMK);
    settings.shots.second_shot.trail_rate = 50;
    settings.shots.second_shot.trail_scale = 50;
    settings.shots.second_shot.fuse_shown_ms = 5000;
    settings.shots.second_shot.fuse_ms = 20000;
    settings.shots.second_shot.detonation = Detonation::EXPLODES;
    settings.shots.second_shot.flight = Flight::BURROWING;
    // Nothing reads these two for a burrowing shot; the weapon holds 50 in
    // each, as the game's does.
    settings.shots.second_shot.extra_layers = 50;
    settings.shots.second_shot.bounce_percent = 50;
    set_dig_sprites(settings.shots.second_shot, {sprite(Sprite::MOLEDIVE), sprite(Sprite::MOLEDIG1),
                                                 sprite(Sprite::MOLEDIG2), sprite(Sprite::MOLEDIG2)});
    set_digging_sound(settings.shots.second_shot, looping(EffectSample::MOLE_BOMB_DIGGING_LOOP));
    set_weapon_settings(weapon, settings);
}

void air_strike(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.defined = 0;
    weapon.hotkey_group = 6;
    weapon.aim_style = AimStyle::TARGETED;
    AirStrikeWeapon strike{};
    strike.one_by_one = 87;
    strike.spacing = 32;
    strike.sound = sound(EffectSample::AIR_STRIKE);
    strike.drop_speed = 100;
    strike.drop = AirStrikeDrop::SHOTS;
    strike.drops = 5;
    ShotSet shots{};
    shots.first_shot = ordinary_shot();
    shots.first_shot.hits = 0x2187EU;
    shots.first_shot.explosion_size = 30;
    shots.first_shot.sprite = sprite(Sprite::AIRMISL);
    shots.first_shot.spin_mode = 2;
    shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    shots.first_shot.trail_rate = 10;
    shots.first_shot.fuse_ms = 9000;
    shots.first_shot.flight = Flight::BALLISTIC;
    shots.first_shot.extra_layers = 0x400000U;
    shots.first_shot.bounce_percent = 1;
    shots.first_shot.bounce_directions = 0x8U;
    shots.shape = 2;
    set_drop_shots(strike, shots);
    set_strike_settings(weapon, strike);
    weapon.unknown_2 = 100;
    weapon.unknown_1 = 50;
}

void napalm_strike(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.defined = 0;
    weapon.hotkey_group = 6;
    weapon.aim_style = AimStyle::TARGETED;
    AirStrikeWeapon strike{};
    strike.type = 70;
    strike.one_by_one = 88;
    strike.drops = 5;
    strike.spacing = 48;
    strike.drop_speed = 100;
    strike.sound = sound(EffectSample::AIR_STRIKE);
    strike.drop = AirStrikeDrop::SHOTS;
    ShotSet shots{};
    shots.shape = 2;
    shots.first_shot = ordinary_shot();
    shots.first_shot.hits = 0x2187EU;
    shots.first_shot.explosion_size = 25;
    shots.first_shot.sprite = sprite(Sprite::AIRMISL);
    shots.first_shot.spin_mode = 2;
    shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    shots.first_shot.trail_rate = 10;
    shots.first_shot.fuse_ms = 500;
    shots.first_shot.flight = Flight::BALLISTIC;
    shots.first_shot.extra_layers = 0x400000U;
    shots.first_shot.bounce_percent = 1;
    shots.first_shot.bounce_directions = 0x8U;
    shots.fragments[fragment::KIND] = std::to_underlying(Fragments::FIRE);
    shots.fragments[fire_fragment::FLAMES] = 10;
    shots.fragments[fire_fragment::SPREAD_MS] = 100;
    shots.fragments[fire_fragment::LIFETIME_MS] = 5000;
    set_drop_shots(strike, shots);
    set_strike_settings(weapon, strike);
    weapon.unknown_1 = 1;
}

void postal_strike(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.defined = 0;
    weapon.hotkey_group = 6;
    weapon.aim_style = AimStyle::TARGETED;
    AirStrikeWeapon strike{};
    strike.type = 200;
    strike.one_by_one = 89;
    strike.drops = 5;
    strike.spacing = 32;
    strike.drop_speed = 100;
    strike.sound = sound(EffectSample::AIR_STRIKE);
    strike.drop = AirStrikeDrop::SHOTS;
    ShotSet shots{};
    shots.shape = 2;
    shots.first_shot = ordinary_shot();
    shots.first_shot.hits = 0x2187EU;
    shots.first_shot.explosion_size = 50;
    shots.first_shot.sprite = sprite(Sprite::LETTER1);
    shots.first_shot.spin_mode = 5;
    shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    shots.first_shot.speed_percent = 90;
    shots.first_shot.wind_percent = 70;
    shots.first_shot.wobble_percent = 100;
    shots.first_shot.fuse_ms = 20000;
    shots.first_shot.flight = Flight::BALLISTIC;
    shots.first_shot.extra_layers = 0x400000U;
    shots.first_shot.bounce_percent = 1;
    shots.first_shot.bounce_directions = 0x8U;
    set_drop_shots(strike, shots);
    set_strike_settings(weapon, strike);
    weapon.unknown_1 = 20;
    weapon.unknown_2 = 100;
}

void mine_strike(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.defined = 0;
    weapon.hotkey_group = 6;
    weapon.aim_style = AimStyle::TARGETED;
    AirStrikeWeapon strike{};
    strike.one_by_one = 87;
    strike.drops = 5;
    strike.spacing = 50;
    strike.drop_speed = 100;
    strike.sound = sound(EffectSample::AIR_STRIKE);
    MineSettings mine{};
    mine.arm_ms = 5;
    mine.trigger_radius = 48;
    mine.fuse_ms = 3000;
    mine.unknown_1 = 50;
    mine.strength = 50;
    mine.target_layers = pick(choose.mine_strike_mines_narrowed, 0x3CU, 0x7CU);
    mine.unknown_2 = 100;
    set_drop_mines(strike, mine);
    set_strike_settings(weapon, strike);
    weapon.unknown_1 = 50;
    weapon.unknown_2 = 100;
}

void mole_squadron(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.defined = 0;
    weapon.hotkey_group = 6;
    weapon.aim_style = AimStyle::TARGETED;
    AirStrikeWeapon strike{};
    strike.drops = 5;
    strike.one_by_one = 87;
    strike.spacing = 50;
    strike.drop_speed = 100;
    strike.sound = sound(EffectSample::AIR_STRIKE);
    strike.drop = AirStrikeDrop::SHOTS;
    ShotSet shots{};
    shots.shape = 2;
    shots.first_shot = ordinary_shot();
    shots.first_shot.hits = 0x2187CU;
    shots.first_shot.explosion_size = 30;
    shots.first_shot.cycle_length = 1;
    shots.first_shot.sprite = sprite(Sprite::LSHPWLK);
    shots.first_shot.spin_mode = 6;
    shots.first_shot.trail_kind = sprite(Sprite::KAMISMK);
    shots.first_shot.trail_rate = 50;
    shots.first_shot.trail_scale = 50;
    shots.first_shot.fuse_shown_ms = 5000;
    shots.first_shot.fuse_ms = 60000;
    shots.first_shot.flight = Flight::BURROWING;
    // Nothing reads these two for a burrowing shot; the weapon holds 50 in
    // each, as the game's does.
    shots.first_shot.extra_layers = 50;
    shots.first_shot.bounce_percent = 50;
    set_dig_sprites(shots.first_shot, {sprite(Sprite::MOLEDIVE), sprite(Sprite::MOLEDIG1), sprite(Sprite::MOLEDIG2),
                                       sprite(Sprite::MOLEDIG2)});
    set_digging_sound(shots.first_shot, looping(EffectSample::MOLE_BOMB_DIGGING_LOOP));
    set_drop_shots(strike, shots);
    set_strike_settings(weapon, strike);
    weapon.unknown_1 = 50;
    weapon.unknown_2 = 100;
}

void blow_torch(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 7;
    weapon.kept = 1;
    weapon.retreat_time = -1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::BLOW_TORCH);
    ToolSettings settings{};
    settings.tool_ms = 5000;
    settings.damage = 15;
    settings.strength = 30;
    settings.degrees = 45;
    set_weapon_settings(weapon, settings);
}

void pneumatic_drill(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 7;
    weapon.kept = 1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::PNEUMATIC_DRILL);
    weapon.retreat_time = -1;
    ToolSettings settings{};
    settings.tool_ms = 5000;
    settings.damage = 15;
    settings.strength = 30;
    settings.degrees = 45;
    set_weapon_settings(weapon, settings);
}

void girder(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.ends_turn = 0;
    weapon.hotkey_group = 7;
    weapon.retreat_time = -1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::GIRDER);
}

void baseball_bat(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 7;
    weapon.kept = 1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::BASEBALL_BAT);
    weapon.parameter = 120;
    weapon.options = 30;
}

void bridgekit(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.ends_turn = 0;
    weapon.hotkey_group = 7;
    weapon.shot_limit = 5;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::GIRDER);
    weapon.retreat_time = pick(choose.missile_and_mortar_own_types, 0, -1);
}

void ninja_rope(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    weapon.hotkey_group = 8;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::NINJA_ROPE);
    weapon.options = rope_options({.unknown_1 = 3, .unknown_2 = 100, .swing_mode = 1});
}

void bungee(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    weapon.hotkey_group = 8;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::BUNGEE);
}

void parachute(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    weapon.hotkey_group = 8;
    weapon.retreat_time = -1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::PARACHUTE);
}

void teleport(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.ends_turn = 0;
    weapon.hotkey_group = 8;
    weapon.retreat_time = -1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::TELEPORT);
}

void scales(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 8;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::SCALES);
    weapon.retreat_time = -1;
}

void super_banana(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 9;
    weapon.type = std::to_underlying(AimedType::THROWN);
    weapon.aim_style = AimStyle::AIMED;
    LaunchSettings settings{};
    settings.shots.shape = 2;
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_size = 75;
    settings.shots.first_shot.sprite = sprite(Sprite::BANANA);
    settings.shots.first_shot.spin_mode = 1;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 3000;
    settings.shots.first_shot.fuse_ms = 10000;
    settings.shots.first_shot.detonation = Detonation::EXPLODES;
    settings.shots.first_shot.flight = Flight::BALLISTIC;
    settings.shots.first_shot.extra_layers = 0x42187EU;
    settings.shots.first_shot.bounce_percent = 60;
    settings.shots.first_shot.friction_percent = 100;
    settings.shots.first_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.first_shot, sound(EffectSample::BANANA_IMPACT));
    settings.shots.fragments[fragment::KIND] = std::to_underlying(Fragments::SECOND_SHOTS);
    settings.shots.fragments[fragment::COUNT] = 5;
    settings.shots.fragments[fragment::SPEED_PERCENT] = 45;
    settings.shots.fragments[fragment::SPEED_SPREAD_PERCENT] = 30;
    settings.shots.fragments[fragment::TURN_DEGREES] = 25;
    settings.shots.second_shot = ordinary_shot();
    settings.shots.second_shot.explosion_size = 75;
    settings.shots.second_shot.cycle_length = 1;
    settings.shots.second_shot.sprite = sprite(Sprite::BANANA);
    settings.shots.second_shot.spin_mode = 1;
    settings.shots.second_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.second_shot.fuse_ms = 9000;
    settings.shots.second_shot.detonation = Detonation::EXPLODES;
    settings.shots.second_shot.flight = Flight::BALLISTIC;
    settings.shots.second_shot.extra_layers = 0x42187EU;
    settings.shots.second_shot.bounce_percent = 60;
    settings.shots.second_shot.friction_percent = 100;
    settings.shots.second_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.second_shot, sound(EffectSample::BANANA_IMPACT));
    set_weapon_settings(weapon, settings);
    weapon.unknown_2 = 100;
}

void holy_grenade(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 9;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::THROWN);
    LaunchSettings settings{};
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.fuse_ticks = 1;
    settings.shots.shape = 2;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_size = 100;
    settings.shots.first_shot.sprite = sprite(Sprite::HGRENADE);
    settings.shots.first_shot.spin_mode = 1;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 3000;
    settings.shots.first_shot.fuse_ms = 3000;
    settings.shots.first_shot.delay_waits_for_rest = 1;
    settings.shots.first_shot.delay_sound = sound(EffectSample::HOLY_GRENADE);
    settings.shots.first_shot.delay_ms = 1800;
    settings.shots.first_shot.flight = Flight::BALLISTIC;
    settings.shots.first_shot.extra_layers = pick(choose.older_control_rules, 0x4042185EU, 0x4042187EU);
    settings.shots.first_shot.bounce_percent = 30;
    settings.shots.first_shot.friction_percent = 100;
    settings.shots.first_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.first_shot, sound(EffectSample::HOLY_GRENADE_IMPACT));
    set_weapon_settings(weapon, settings);
    weapon.unknown_1 = 50;
}

void flame_thrower(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 9;
    weapon.kept = 1;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::FLAME_THROWER);
    FlameSettings settings{};
    settings.mode = std::to_underlying(FiringMode::STREAM);
    settings.burst = 56;
    settings.spread_ms = 400;
    settings.lifetime_ms = 2000;
    set_weapon_settings(weapon, settings);
    weapon.unknown_2 = 100;
}

void sally_army(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 9;
    weapon.aim_style = AimStyle::PLACED;
    LaunchSettings settings{};
    settings.mode = std::to_underlying(PlacingMode::DROPPED);
    settings.shots.shape = 2;
    settings.shots.fixed_power_percent = 5;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_size = 75;
    settings.shots.first_shot.sprite = sprite(Sprite::SALLY);
    settings.shots.first_shot.spin_mode = 6;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.fuse_ms = 10000;
    settings.shots.first_shot.flight_sound = looping(EffectSample::SALVATION_ARMY);
    settings.shots.first_shot.detonation = Detonation::EXPLODES;
    settings.shots.first_shot.flight = Flight::WALKING;
    settings.shots.first_shot.extra_layers = 0x42187EU;
    set_walk_lift(settings.shots.first_shot, -8);
    set_flying_layers(settings.shots.first_shot, 0x42187EU);
    set_walk_speed_percent(settings.shots.first_shot, 33);
    set_climb_pixels(settings.shots.first_shot, 4);
    set_drop_jump(settings.shots.first_shot, {.degrees = 45, .power = 25, .sound = 0});
    set_stuck_jump(settings.shots.first_shot, {.degrees = 0, .power = 100, .sound = sound(EffectSample::SHEEP_BAA)});
    settings.shots.fragments[fragment::KIND] = std::to_underlying(Fragments::SECOND_SHOTS);
    settings.shots.fragments[fragment::COUNT] = 5;
    settings.shots.fragments[fragment::SPEED_PERCENT] = 35;
    settings.shots.fragments[fragment::SPEED_SPREAD_PERCENT] = 50;
    settings.shots.fragments[fragment::TURN_DEGREES] = 60;
    settings.shots.second_shot = ordinary_shot();
    settings.shots.second_shot.hits = 0x2187EU;
    settings.shots.second_shot.explosion_size = 60;
    settings.shots.second_shot.cycle_length = 1;
    settings.shots.second_shot.sprite = sprite(Sprite::TAMBORIN);
    settings.shots.second_shot.spin_mode = 1;
    settings.shots.second_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.second_shot.fuse_ms = 10000;
    settings.shots.second_shot.delay_ms = 1800;
    settings.shots.second_shot.flight = Flight::BALLISTIC;
    settings.shots.second_shot.extra_layers = 0x400000U;
    settings.shots.second_shot.bounce_percent = 1;
    settings.shots.second_shot.bounce_directions = 0x8U;
    set_weapon_settings(weapon, settings);
}

void mb_bomb(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.defined = 0;
    weapon.hotkey_group = 9;
    weapon.aim_style = AimStyle::TARGETED;
    AirStrikeWeapon strike{};
    strike.drop = AirStrikeDrop::SHOTS;
    strike.type = 260;
    strike.drops = 1;
    ShotSet shots{};
    shots.first_shot.hits = 0x2187EU;
    shots.first_shot.explosion_push_percent = 100;
    shots.first_shot.explosion_size = 100;
    shots.first_shot.sprite = sprite(Sprite::MBBOMB);
    shots.first_shot.spin_mode = 5;
    shots.first_shot.trail_kind = sprite(Sprite::QEXHAUST);
    shots.first_shot.trail_rate = 5;
    shots.first_shot.trail_scale = 20;
    shots.first_shot.bubble_rate = 200;
    shots.first_shot.speed_percent = 90;
    shots.first_shot.wind_percent = 70;
    shots.first_shot.wobble_percent = 100;
    shots.first_shot.gravity_percent = 100;
    shots.first_shot.fuse_ms = 9000;
    shots.first_shot.flight = Flight::BALLISTIC;
    shots.first_shot.extra_layers = 0x400000U;
    shots.first_shot.bounce_percent = 1;
    shots.first_shot.bounce_directions = 0x8U;
    shots.shape = 2;
    set_drop_shots(strike, shots);
    set_strike_settings(weapon, strike);
    weapon.unknown_2 = 100;
    weapon.unknown_1 = 25;
}

void petrol_bomb(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 10;
    weapon.kept = 1;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::THROWN);
    LaunchSettings settings{};
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.fuse_ticks = 1;
    settings.shots.shape = 2;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.hits = 0x2187EU;
    settings.shots.first_shot.sprite = sprite(Sprite::PETROLBM);
    settings.shots.first_shot.spin_mode = 1;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_ms = 9000;
    settings.shots.first_shot.flight = Flight::BALLISTIC;
    settings.shots.first_shot.extra_layers = 0x400000U;
    settings.shots.first_shot.bounce_percent = 1;
    settings.shots.first_shot.friction_percent = 100;
    settings.shots.first_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.first_shot, sound(EffectSample::GRENADE_IMPACT));
    settings.shots.fragments[fragment::KIND] = std::to_underlying(Fragments::FIRE);
    settings.shots.fragments[fire_fragment::FLAMES] = 40;
    settings.shots.fragments[fire_fragment::SPREAD_MS] = 100;
    settings.shots.fragments[fire_fragment::LIFETIME_MS] = 5000;
    settings.shots.fragments[fire_fragment::LASTING] = 1;
    set_weapon_settings(weapon, settings);
    weapon.unknown_1 = 25;
}

void skunk(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 10;
    weapon.aim_style = AimStyle::PLACED;
    LaunchSettings settings{};
    settings.mode = std::to_underlying(PlacingMode::DROPPED);
    settings.shots.shape = 2;
    settings.shots.fixed_power_percent = 5;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.sprite = sprite(Sprite::SKUNK1);
    settings.shots.first_shot.spin_mode = 6;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.fuse_ms = 5000;
    settings.shots.first_shot.flight_sound = looping(EffectSample::SKUNK_WALK_LOOP);
    settings.shots.first_shot.detonation = Detonation::EXPLODES;
    settings.shots.first_shot.flight = Flight::WALKING;
    settings.shots.first_shot.extra_layers = 0x42187EU;
    set_walk_lift(settings.shots.first_shot, -4);
    set_flying_layers(settings.shots.first_shot, 0x42187EU);
    set_walk_speed_percent(settings.shots.first_shot, 100);
    set_climb_pixels(settings.shots.first_shot, 4);
    set_stuck_jump(settings.shots.first_shot,
                   {.degrees = 15, .power = 100, .sound = sound(EffectSample::SKUNK_SQUEAK)});
    settings.shots.fragments[fragment::KIND] = std::to_underlying(Fragments::SECOND_SHOTS);
    settings.shots.fragments[fragment::COUNT] = 1;
    settings.shots.second_shot = ordinary_shot();
    settings.shots.second_shot.explosion_size = 30;
    settings.shots.second_shot.cycle_length = 1;
    settings.shots.second_shot.sprite = sprite(Sprite::SKUNK1);
    settings.shots.second_shot.spin_mode = 6;
    settings.shots.second_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.second_shot.fuse_shown_ms = 5000;
    settings.shots.second_shot.fuse_ms = 5000;
    settings.shots.second_shot.flight_sound = looping(EffectSample::SKUNK_GAS_LOOP);
    settings.shots.second_shot.detonation = Detonation::EXPLODES;
    settings.shots.second_shot.flight = Flight::WALKING;
    settings.shots.second_shot.extra_layers = 0x42187EU;
    set_walk_lift(settings.shots.second_shot, -4);
    settings.shots.second_shot.gas_delay_ms = 1;
    settings.shots.second_shot.gas_strength = 5;
    settings.shots.second_shot.alternate_sprite = sprite(Sprite::SKUNK2);
    set_flying_layers(settings.shots.second_shot, 0x42187EU);
    set_walk_speed_percent(settings.shots.second_shot, 100);
    set_climb_pixels(settings.shots.second_shot, 4);
    set_stuck_jump(settings.shots.second_shot,
                   {.degrees = 15, .power = 100, .sound = sound(EffectSample::SKUNK_SQUEAK)});
    set_weapon_settings(weapon, settings);
}

void ming_vase(WeaponDef& weapon, const Choices& choose) {
    common_values(weapon);
    weapon.hotkey_group = 10;
    weapon.retreat_time = 5000;
    weapon.aim_style = AimStyle::PLACED;
    LaunchSettings settings{};
    settings.mode = std::to_underlying(PlacingMode::DROPPED);
    settings.shots.shape = 2;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_drop_percent = 50;
    settings.shots.first_shot.explosion_size = 75;
    settings.shots.first_shot.sprite = sprite(Sprite::VASE);
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.fuse_ms = 5000;
    settings.shots.first_shot.flight = Flight::BALLISTIC;
    settings.shots.first_shot.extra_layers = pick(choose.older_control_rules, 0x42185EU, 0x42187EU);
    settings.shots.first_shot.bounce_percent = 30;
    settings.shots.first_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.first_shot, sound(EffectSample::GRENADE_IMPACT));
    settings.shots.fixed_power_percent = 5;
    settings.shots.fuse_ticks = 1;
    settings.shots.fragments[fragment::KIND] = std::to_underlying(Fragments::SECOND_SHOTS);
    settings.shots.fragments[fragment::COUNT] = 3;
    settings.shots.fragments[fragment::SPEED_PERCENT] = 40;
    settings.shots.fragments[fragment::TURN_DEGREES] = 25;
    settings.shots.fragments[fragment::SPEED_SPREAD_PERCENT] = 30;
    settings.shots.second_shot = ordinary_shot();
    settings.shots.second_shot.hits = 0x2187EU;
    settings.shots.second_shot.explosion_drop_percent = 50;
    settings.shots.second_shot.explosion_size = 75;
    settings.shots.second_shot.cycle_length = 3;
    settings.shots.second_shot.sprite = sprite(Sprite::VASEBIT1);
    settings.shots.second_shot.spin_mode = 5;
    settings.shots.second_shot.trail_kind = sprite(Sprite::WEXHAUST);
    settings.shots.second_shot.fuse_ms = 9000;
    settings.shots.second_shot.flight = Flight::BALLISTIC;
    settings.shots.second_shot.extra_layers = pick(choose.older_control_rules, 0x42185EU, 0x42187EU);
    settings.shots.second_shot.bounce_percent = 30;
    settings.shots.second_shot.bounce_directions = 0x8U;
    set_bounce_sound(settings.shots.second_shot, sound(EffectSample::GRENADE_IMPACT));
    set_weapon_settings(weapon, settings);
    weapon.unknown_1 = 50;
    weapon.unknown_2 = 100;
}

void sheep_strike(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.defined = 0;
    weapon.hotkey_group = 10;
    weapon.aim_style = AimStyle::TARGETED;
    AirStrikeWeapon strike{};
    strike.one_by_one = 90;
    strike.drops = 5;
    strike.spacing = 32;
    strike.drop_speed = 100;
    strike.sound = sound(EffectSample::FRENCH_ANTHEM);
    strike.drop = AirStrikeDrop::SHOTS;
    ShotSet shots{};
    shots.first_shot = ordinary_shot();
    shots.first_shot.bubble_rate = 0;
    shots.first_shot.explosion_size = 50;
    shots.first_shot.sprite = sprite(Sprite::SHEEPBRN);
    shots.first_shot.spin_mode = 1;
    shots.first_shot.trail_kind = sprite(Sprite::KAMISMK);
    shots.first_shot.trail_rate = 20;
    shots.first_shot.trail_scale = 50;
    shots.first_shot.fuse_ms = 9000;
    shots.first_shot.flight = Flight::BALLISTIC;
    shots.first_shot.extra_layers = 0x40007EU;
    shots.first_shot.bounce_percent = 50;
    shots.first_shot.friction_percent = 30;
    shots.first_shot.bounce_directions = 0x8U;
    shots.first_shot.reflect_percent = 50;
    shots.first_shot.bounce_explosion_push = 100;
    shots.first_shot.bounce_explosion_size = 50;
    shots.first_shot.bounces_left = 2;
    shots.shape = 2;
    set_drop_shots(strike, shots);
    set_strike_settings(weapon, strike);
    weapon.unknown_1 = 10;
    weapon.unknown_2 = 100;
}

void carpet_bomb(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.defined = 0;
    weapon.hotkey_group = 10;
    weapon.aim_style = AimStyle::TARGETED;
    AirStrikeWeapon strike{};
    strike.one_by_one = 91;
    strike.drops = 5;
    strike.spacing = 32;
    strike.drop_speed = 100;
    strike.sound = sound(EffectSample::AIR_STRIKE);
    strike.drop = AirStrikeDrop::SHOTS;
    ShotSet shots{};
    shots.shape = 2;
    shots.first_shot = ordinary_shot();
    shots.first_shot.explosion_size = 30;
    shots.first_shot.sprite = sprite(Sprite::CARPET2);
    shots.first_shot.spin_mode = 6;
    shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    shots.first_shot.fuse_ms = 9000;
    shots.first_shot.flight = Flight::BALLISTIC;
    shots.first_shot.extra_layers = 0x40007EU;
    shots.first_shot.bounce_percent = 70;
    shots.first_shot.friction_percent = 30;
    shots.first_shot.bounce_directions = 0x8U;
    shots.first_shot.reflect_percent = 50;
    shots.first_shot.bounce_explosion_push = 100;
    shots.first_shot.bounce_explosion_size = 30;
    shots.first_shot.bounces_left = 5;
    set_drop_shots(strike, shots);
    set_strike_settings(weapon, strike);
    weapon.unknown_1 = 10;
    weapon.unknown_2 = 100;
}

void mad_cow(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 11;
    weapon.aim_style = AimStyle::PLACED;
    weapon.type = std::to_underlying(PlacedType::REPEATED);
    LaunchSettings settings{};
    settings.mode = std::to_underlying(PlacingMode::DROPPED);
    settings.shots.shape = 2;
    settings.shots.fixed_power_percent = 5;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_size = 75;
    settings.shots.first_shot.sprite = sprite(Sprite::COWWALK);
    settings.shots.first_shot.spin_mode = 6;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.fuse_ms = 10000;
    settings.shots.first_shot.flight = Flight::WALKING;
    settings.shots.first_shot.extra_layers = 0x42187EU;
    set_walk_lift(settings.shots.first_shot, -10);
    set_flying_layers(settings.shots.first_shot, 0x42187EU);
    set_walk_speed_percent(settings.shots.first_shot, 100);
    set_climb_pixels(settings.shots.first_shot, 4);
    set_drop_jump(settings.shots.first_shot, {.degrees = 45, .power = 25, .sound = sound(EffectSample::COW_MOO)});
    set_stuck_jump(settings.shots.first_shot, {.degrees = -1, .power = 100, .sound = sound(EffectSample::SHEEP_BAA)});
    set_weapon_settings(weapon, settings);
}

void old_woman(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 11;
    weapon.aim_style = AimStyle::PLACED;
    LaunchSettings settings{};
    settings.mode = std::to_underlying(PlacingMode::DROPPED);
    settings.shots.shape = 2;
    settings.shots.fixed_power_percent = 5;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.explosion_size = 75;
    settings.shots.first_shot.sprite = sprite(Sprite::WOMAN);
    settings.shots.first_shot.spin_mode = 6;
    settings.shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.shots.first_shot.fuse_shown_ms = 5000;
    settings.shots.first_shot.fuse_ms = 10000;
    settings.shots.first_shot.flight_sound = looping(EffectSample::OLD_WOMAN);
    settings.shots.first_shot.flight = Flight::WALKING;
    settings.shots.first_shot.extra_layers = 0x42187EU;
    set_flying_layers(settings.shots.first_shot, 0x42187EU);
    set_walk_speed_percent(settings.shots.first_shot, 33);
    set_climb_pixels(settings.shots.first_shot, 4);
    set_drop_jump(settings.shots.first_shot, {.degrees = 45, .power = 25, .sound = 0});
    set_stuck_jump(settings.shots.first_shot, {.degrees = 0, .power = 100, .sound = sound(EffectSample::SHEEP_BAA)});
    set_weapon_settings(weapon, settings);
}

void donkey(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.defined = 0;
    weapon.hotkey_group = 11;
    weapon.aim_style = AimStyle::TARGETED;
    AirStrikeWeapon strike{};
    strike.drops = 1;
    strike.sound = sound(EffectSample::HOLY_DONKEY);
    strike.drop = AirStrikeDrop::SHOTS;
    ShotSet shots{};
    shots.shape = 8;
    shots.first_shot = ordinary_shot();
    shots.first_shot.bubble_rate = 0;
    shots.first_shot.explosion_drop_percent = 100;
    shots.first_shot.explosion_size = 100;
    shots.first_shot.sprite = sprite(Sprite::DONKEY);
    shots.first_shot.spin_mode = 2;
    shots.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    shots.first_shot.gravity_percent = 200;
    shots.first_shot.fuse_ms = 16000;
    shots.first_shot.flight = Flight::BALLISTIC;
    shots.first_shot.extra_layers = 0x76U;
    shots.first_shot.bounce_percent = 70;
    shots.first_shot.bounce_directions = 0x8U;
    shots.first_shot.unknown_2 = 100;
    shots.first_shot.bounce_explosion_push = 100;
    shots.first_shot.bounce_explosion_size = 100;
    set_bounce_sound(shots.first_shot, sound(EffectSample::HOLY_DONKEY_IMPACT));
    set_drop_shots(strike, shots);
    set_strike_settings(weapon, strike);
    weapon.unknown_1 = 50;
    weapon.unknown_2 = 100;
}

void nuclear_bomb(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 11;
    weapon.retreat_time = -1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::NUCLEAR_BOMB);
    NuclearTestSettings settings{};
    settings.water_rise = 120;
    settings.poison = 2;
    set_weapon_settings(weapon, settings);
}

void armageddon(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.defined = 0;
    weapon.hotkey_group = 11;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.retreat_time = -1;
    weapon.type = std::to_underlying(InPlaceType::ARMAGEDDON);
    ArmageddonSettings settings{};
    settings.rain.first_shot = ordinary_shot();
    settings.rain.first_shot.hits = 0x2187EU;
    settings.rain.first_shot.explosion_size = 75;
    settings.rain.first_shot.explosion_size_variance = 50;
    settings.rain.first_shot.sprite = sprite(Sprite::METEOR);
    settings.rain.first_shot.spin_mode = 6;
    settings.rain.first_shot.trail_kind = sprite(Sprite::HEXHAUST);
    settings.rain.first_shot.trail_rate = 50;
    settings.rain.first_shot.trail_scale = 300;
    settings.rain.first_shot.fuse_ms = 9000;
    settings.rain.first_shot.flight = Flight::BALLISTIC;
    settings.rain.first_shot.extra_layers = 0x400000U;
    settings.rain.first_shot.bounce_percent = 1;
    settings.rain.first_shot.bounce_directions = 0x8U;
    settings.rain.shape = 2;
    set_weapon_settings(weapon, settings);
}

void skip_go(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.ends_turn = 0;
    weapon.drop_weight = 0;
    weapon.hotkey_group = 12;
    weapon.retreat_time = -1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::SKIP_GO);
}

void surrender(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.ends_turn = 0;
    weapon.drop_weight = 0;
    weapon.hotkey_group = 12;
    weapon.retreat_time = -1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::SURRENDER);
}

void select_worm(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    weapon.hotkey_group = 12;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::SELECT_WORM);
}

void freeze(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.ends_turn = 0;
    weapon.hotkey_group = 12;
    weapon.retreat_time = -1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::FREEZE);
}

void magic_bullet(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.hotkey_group = 12;
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = std::to_underlying(AimedType::HOMING_PIGEON);
    LaunchSettings settings{};
    settings.mode = std::to_underlying(FiringMode::CHARGED);
    settings.shots.shape = 2;
    settings.shots.fixed_power_percent = 66;
    settings.shots.first_shot = ordinary_shot();
    settings.shots.first_shot.hits = 0x2187EU;
    settings.shots.first_shot.explosion_size = 100;
    settings.shots.first_shot.sprite = sprite(Sprite::BULLET);
    settings.shots.first_shot.spin_mode = 1;
    settings.shots.first_shot.fuse_ms = 10000;
    settings.shots.first_shot.flight_sound = looping(EffectSample::MAGIC_BULLET);
    settings.shots.first_shot.flight = Flight::HOMING;
    set_homing_look(settings.shots.first_shot, {.sprite = sprite(Sprite::BULLET), .spin = 2});
    set_second_trail(settings.shots.first_shot,
                     {.kind = sprite(Sprite::MEXHAUST), .rate = 50, .scale = 100, .bubble_rate = 50});
    set_homing(settings.shots.first_shot, {.homing = Homing::AROUND_LAND, .delay_ms = 100, .left_ms = 9900});
    set_weapon_settings(weapon, settings);
    weapon.unknown_2 = 100;
}

void jet_pack(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    weapon.retreat_time = -1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::JET_PACK);
    weapon.options = 50;
}

void lowgravity(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::UTILITY);
}

void fastwalk(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::UTILITY);
    weapon.parameter = 1;
}

void lasersight(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::UTILITY);
    weapon.parameter = 2;
}

void invisibility(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::UTILITY);
    weapon.parameter = 3;
}

void damagex2(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::UTILITY);
    weapon.parameter = 4;
    weapon.options = 1;
}

void cratespy(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.starts_retreat = 0;
    weapon.ends_turn = 0;
    weapon.type = std::to_underlying(InPlaceType::UTILITY);
    weapon.options = 1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.parameter = 5;
}

void double_time(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.ends_turn = 0;
    weapon.type = std::to_underlying(InPlaceType::UTILITY);
    weapon.retreat_time = -1;
    weapon.options = 1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.parameter = 6;
}

void crate_shower(WeaponDef& weapon, const Choices& /*choose*/) {
    common_values(weapon);
    weapon.ends_turn = 0;
    weapon.retreat_time = -1;
    weapon.type = std::to_underlying(InPlaceType::UTILITY);
    weapon.options = 1;
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.parameter = 7;
}

struct Definition {
    Weapon weapon;
    void (*fill)(WeaponDef&, const Choices&);
};

constexpr std::array<Definition, WEAPON_COUNT> DEFINITIONS{{
    {Weapon::NONE, none},
    {Weapon::BAZOOKA, bazooka},
    {Weapon::HOMING_MISSILE, homing_missile},
    {Weapon::MORTAR, mortar},
    {Weapon::HOMING_PIGEON, homing_pigeon},
    {Weapon::SHEEP_LAUNCHER, sheep_launcher},
    {Weapon::GRENADE, grenade},
    {Weapon::CLUSTER_BOMB, cluster_bomb},
    {Weapon::BANANA_BOMB, banana_bomb},
    {Weapon::AXE, axe},
    {Weapon::EARTH_QUAKE, earth_quake},
    {Weapon::SHOTGUN, shotgun},
    {Weapon::HANDGUN, handgun},
    {Weapon::UZI, uzi},
    {Weapon::MINIGUN, minigun},
    {Weapon::LONGBOW, longbow},
    {Weapon::FIRE_PUNCH, fire_punch},
    {Weapon::DRAGON_BALL, dragon_ball},
    {Weapon::KAMIKAZE, kamikaze},
    {Weapon::SUICIDE_BOMBER, suicide_bomber},
    {Weapon::PROD, prod},
    {Weapon::DYNAMITE, dynamite},
    {Weapon::MINE, mine},
    {Weapon::SHEEP, sheep},
    {Weapon::SUPER_SHEEP, super_sheep},
    {Weapon::AQUA_SHEEP, aqua_sheep},
    {Weapon::MOLE_BOMB, mole_bomb},
    {Weapon::AIR_STRIKE, air_strike},
    {Weapon::NAPALM_STRIKE, napalm_strike},
    {Weapon::POSTAL_STRIKE, postal_strike},
    {Weapon::MINE_STRIKE, mine_strike},
    {Weapon::MOLE_SQUADRON, mole_squadron},
    {Weapon::BLOW_TORCH, blow_torch},
    {Weapon::PNEUMATIC_DRILL, pneumatic_drill},
    {Weapon::GIRDER, girder},
    {Weapon::BASEBALL_BAT, baseball_bat},
    {Weapon::BRIDGEKIT, bridgekit},
    {Weapon::NINJA_ROPE, ninja_rope},
    {Weapon::BUNGEE, bungee},
    {Weapon::PARACHUTE, parachute},
    {Weapon::TELEPORT, teleport},
    {Weapon::SCALES, scales},
    {Weapon::SUPER_BANANA, super_banana},
    {Weapon::HOLY_GRENADE, holy_grenade},
    {Weapon::FLAME_THROWER, flame_thrower},
    {Weapon::SALLY_ARMY, sally_army},
    {Weapon::MB_BOMB, mb_bomb},
    {Weapon::PETROL_BOMB, petrol_bomb},
    {Weapon::SKUNK, skunk},
    {Weapon::MING_VASE, ming_vase},
    {Weapon::SHEEP_STRIKE, sheep_strike},
    {Weapon::CARPET_BOMB, carpet_bomb},
    {Weapon::MAD_COW, mad_cow},
    {Weapon::OLD_WOMAN, old_woman},
    {Weapon::DONKEY, donkey},
    {Weapon::NUCLEAR_BOMB, nuclear_bomb},
    {Weapon::ARMAGEDDON, armageddon},
    {Weapon::SKIP_GO, skip_go},
    {Weapon::SURRENDER, surrender},
    {Weapon::SELECT_WORM, select_worm},
    {Weapon::FREEZE, freeze},
    {Weapon::MAGIC_BULLET, magic_bullet},
    {Weapon::JET_PACK, jet_pack},
    {Weapon::LOWGRAVITY, lowgravity},
    {Weapon::FASTWALK, fastwalk},
    {Weapon::LASERSIGHT, lasersight},
    {Weapon::INVISIBILITY, invisibility},
    {Weapon::DAMAGEX2, damagex2},
    {Weapon::CRATESPY, cratespy},
    {Weapon::DOUBLE_TIME, double_time},
    {Weapon::CRATE_SHOWER, crate_shower},
}};

// Every kind once.
static_assert([] {
    std::array<bool, WEAPON_COUNT> seen{};
    for (const Definition& definition : DEFINITIONS) {
        const std::size_t index = weapon_index(definition.weapon);
        if (index >= WEAPON_COUNT || seen.at(index)) {
            return false;
        }
        seen.at(index) = true;
    }
    return std::ranges::all_of(seen, [](bool kind) { return kind; });
}());

}  // namespace

void fill_defaults(std::array<WeaponDef, WEAPON_COUNT>& weapons, const Choices& choose) {
    weapons = {};
    for (const Definition& definition : DEFINITIONS) {
        definition.fill(weapons[weapon_index(definition.weapon)], choose);
    }
}

}  // namespace wh::sim::setup::weapon_defaults
