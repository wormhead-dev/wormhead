// SPDX-License-Identifier: GPL-3.0-or-later
// The scheme's weapon settings: which of a kind's fields each of the
// scheme's weapon parameters (wh/sim/state/weapon_parameters.hh) sets, and
// how it is read.
#include <setup/weapon_defaults.hh>
#include <weapons/homing_shot.hh>
#include <weapons/weapon_settings.hh>

#include <wh/sim/state/air_strike.hh>
#include <wh/sim/state/projectile.hh>

#include <array>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace wh::sim::setup::weapon_defaults {

namespace {

// Sets byte `index` of a word, counted from the low end.
void set_byte(std::int32_t& word, unsigned index, std::int32_t value) {
    const unsigned shift = 8 * index;
    const auto bits = std::bit_cast<std::uint32_t>(word) & ~(0xFFu << shift);
    word = std::bit_cast<std::int32_t>(bits | (static_cast<std::uint32_t>(value) & 0xFFu) << shift);
}

// A byte the table divides by, which the build has made at least 1.
std::int32_t divisor(std::uint8_t value) {
    assert(value != 0);
    return value;
}

void apply_common(WeaponDef& weapon, const ParameterCommon& common) {
    weapon.drop_weight = common.drop_weight;
    weapon.crate_payload = common.crate_payload;
    weapon.kept = common.kept;
    weapon.retreat_time = common.retreat_seconds * 1000;
}

struct Settings {
    Weapon weapon;
    void (*apply)(WeaponDef&, const WeaponParameters&);
};

void bazooka(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.bazooka;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.first_shot.wind_percent = scheme.wind_percent;
    });
}

void homing_missile(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.homing_missile;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        homing_delay_ms(settings.shots.first_shot) = scheme.homing_delay_ms.value();
        homing_left_ms(settings.shots.first_shot) = scheme.homing_left_ms.value();
    });
}

void mortar(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.mortar;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.first_shot.wind_percent = scheme.wind_percent;
        settings.shots.fragments[fragment::COUNT] = scheme.fragment_count;
        settings.shots.fragments[fragment::SPEED_PERCENT] = scheme.fragment_speed_percent.value();
        settings.shots.fragments[fragment::TURN_DEGREES] = scheme.fragment_turn_degrees;
        settings.shots.second_shot.explosion_size = scheme.fragment_explosion_size;
    });
}

void homing_pigeon(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.homing_pigeon;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        homing_delay_ms(settings.shots.first_shot) = scheme.homing_delay_ms.value();
        homing_left_ms(settings.shots.first_shot) = scheme.homing_left_ms.value();
    });
}

void sheep_launcher(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.sheep_launcher;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.second_shot.explosion_size = scheme.explosion_size;
        settings.shots.second_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.second_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.second_shot.fuse_ms = scheme.fuse_seconds * 1000;
    });
}

void grenade(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.grenade;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.first_shot.fuse_ms = scheme.fuse_seconds * 1000;
        settings.shots.first_shot.wind_percent = scheme.wind_percent;
    });
}

void cluster_bomb(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.cluster_bomb;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.first_shot.fuse_ms = scheme.fuse_seconds * 1000;
        settings.shots.first_shot.wind_percent = scheme.wind_percent;
        settings.shots.fragments[fragment::COUNT] = scheme.fragment_count;
        settings.shots.fragments[fragment::SPEED_PERCENT] = scheme.fragment_speed_percent.value();
        settings.shots.fragments[fragment::TURN_DEGREES] = scheme.fragment_turn_degrees;
        settings.shots.second_shot.explosion_size = scheme.fragment_explosion_size;
    });
}

void banana_bomb(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.banana_bomb;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.first_shot.fuse_ms = scheme.fuse_seconds * 1000;
        settings.shots.first_shot.wind_percent = scheme.wind_percent;
        settings.shots.fragments[fragment::COUNT] = scheme.fragment_count;
        settings.shots.fragments[fragment::SPEED_PERCENT] = scheme.fragment_speed_percent.value();
        settings.shots.fragments[fragment::TURN_DEGREES] = scheme.fragment_turn_degrees;
        settings.shots.second_shot.explosion_size = scheme.fragment_explosion_size;
    });
}

void axe(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.axe;
    apply_common(weapon, scheme.common);
    set_byte(weapon.options, 0, scheme.unknown_1);
}

void shotgun(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.shotgun;
    apply_common(weapon, scheme.common);
    change_weapon_settings<GunSettings>(weapon, [&](GunSettings& settings) {
        settings.damage = scheme.damage;
        settings.push_percent = scheme.push_percent;
        settings.unknown_1 = scheme.unknown_1;
        settings.burst = scheme.burst;
        settings.wobble_degrees = scheme.wobble_degrees;
    });
}

void handgun(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.handgun;
    apply_common(weapon, scheme.common);
    change_weapon_settings<GunSettings>(weapon, [&](GunSettings& settings) {
        settings.damage = scheme.damage;
        settings.push_percent = scheme.push_percent;
        settings.unknown_1 = scheme.unknown_1;
        settings.burst = scheme.burst;
        settings.wobble_degrees = scheme.wobble_degrees;
    });
}

void uzi(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.uzi;
    apply_common(weapon, scheme.common);
    change_weapon_settings<GunSettings>(weapon, [&](GunSettings& settings) {
        settings.damage = scheme.damage;
        settings.push_percent = scheme.push_percent;
        settings.unknown_1 = scheme.unknown_1;
        settings.burst = scheme.burst;
        settings.wobble_degrees = scheme.wobble_degrees;
    });
}

void minigun(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.minigun;
    apply_common(weapon, scheme.common);
    change_weapon_settings<GunSettings>(weapon, [&](GunSettings& settings) {
        settings.damage = scheme.damage;
        settings.push_percent = scheme.push_percent;
        settings.unknown_1 = scheme.unknown_1;
        settings.burst = scheme.burst;
        settings.wobble_degrees = scheme.wobble_degrees;
    });
}

void longbow(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.longbow;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon,
                                           [&](LaunchSettings& settings) { settings.shots.shape = scheme.shape; });
}

void fire_punch(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.fire_punch;
    apply_common(weapon, scheme.common);
    change_weapon_settings<FirePunchSettings>(weapon, [&](FirePunchSettings& settings) {
        settings.strength = scheme.strength;
        settings.degrees = scheme.degrees;
        settings.damage = scheme.damage;
        settings.rise = scheme.rise;
    });
}

void dragon_ball(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.dragon_ball;
    apply_common(weapon, scheme.common);
    change_weapon_settings<DragonBallSettings>(weapon, [&](DragonBallSettings& settings) {
        settings.strength = scheme.strength;
        settings.degrees = scheme.degrees;
        settings.damage = scheme.damage;
        settings.range_ms = scheme.range_ms.value();
    });
}

void kamikaze(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.kamikaze;
    apply_common(weapon, scheme.common);
    change_weapon_settings<KamikazeSettings>(weapon, [&](KamikazeSettings& settings) {
        settings.strength = scheme.strength;
        settings.degrees = scheme.degrees;
        settings.damage = scheme.damage;
        settings.flight_ms = scheme.flight_ms.value();
        settings.blast_strength = scheme.blast_strength;
    });
}

void prod(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.prod;
    apply_common(weapon, scheme.common);
    if (scheme.damage == 0) {
        weapon.ends_turn = 0;
    }
    change_weapon_settings<ProdSettings>(weapon, [&](ProdSettings& settings) {
        settings.strength = scheme.strength;
        settings.degrees = scheme.degrees;
        settings.damage = scheme.damage;
    });
}

void dynamite(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.dynamite;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.first_shot.fuse_ms = scheme.fuse_seconds * 1000;
    });
}

void mine(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.mine;
    apply_common(weapon, scheme.common);
    change_weapon_settings<PlacedMineSettings>(weapon, [&](PlacedMineSettings& settings) {
        settings.mine.strength = scheme.strength;
        settings.mine.unknown_2 = scheme.unknown_2;
        settings.mine.unknown_1 = scheme.unknown_1;
        settings.mine.arm_ms = scheme.arm_seconds * 1000;
    });
}

void sheep(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.sheep;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.first_shot.fuse_ms = scheme.fuse_seconds * 1000;
    });
}

void super_sheep(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.super_sheep;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.first_shot.fuse_ms = scheme.fuse_seconds * 1000;
    });
}

void aqua_sheep(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.super_sheep;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.first_shot.fuse_ms = scheme.fuse_seconds * 1000;
    });
}

void mole_bomb(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.mole_bomb;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.second_shot.explosion_size = scheme.explosion_size;
        settings.shots.second_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.second_shot.explosion_drop_percent = scheme.explosion_drop_percent;
    });
}

void air_strike(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.air_strike;
    apply_common(weapon, scheme.common);
    change_strike_settings(weapon, [&](AirStrikeWeapon& strike) {
        strike.drops = scheme.drops;
        ShotSet shots = drop_shots(strike);
        shots.first_shot.explosion_size = scheme.explosion_size;
        shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        set_drop_shots(strike, shots);
    });
}

void napalm_strike(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.napalm_strike;
    apply_common(weapon, scheme.common);
    change_strike_settings(weapon, [&](AirStrikeWeapon& strike) {
        strike.drops = scheme.drops;
        ShotSet shots = drop_shots(strike);
        shots.first_shot.explosion_size = scheme.explosion_size;
        shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        shots.fragments[fire_fragment::FLAMES] = scheme.flames;
        shots.fragments[fire_fragment::LIFETIME_MS] = scheme.flame_lifetime_twentieths * 50;
        shots.fragments[fire_fragment::SPREAD_MS] = 10000 / divisor(scheme.flame_spread_divisor);
        set_drop_shots(strike, shots);
    });
}

void blow_torch(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.blow_torch;
    apply_common(weapon, scheme.common);
    change_weapon_settings<ToolSettings>(weapon, [&](ToolSettings& settings) {
        settings.strength = scheme.strength;
        settings.degrees = scheme.degrees;
        settings.damage = scheme.damage;
        settings.tool_ms = scheme.tool_ms.value();
    });
}

void pneumatic_drill(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.pneumatic_drill;
    apply_common(weapon, scheme.common);
    change_weapon_settings<ToolSettings>(weapon, [&](ToolSettings& settings) {
        settings.strength = scheme.strength;
        settings.degrees = scheme.degrees;
        settings.damage = scheme.damage;
        settings.tool_ms = scheme.tool_ms.value();
    });
}

void girder(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.girder;
    apply_common(weapon, scheme.common);
}

void baseball_bat(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.baseball_bat;
    apply_common(weapon, scheme.common);
    weapon.parameter = scheme.parameter;
    weapon.options = scheme.options;
}

void ninja_rope(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.ninja_rope;
    apply_common(weapon, scheme.common);
    set_byte(weapon.options, 0, scheme.unknown_1);
    set_byte(weapon.options, 1, scheme.unknown_2);
    set_byte(weapon.options, 2, scheme.swing_mode);
}

void bungee(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.bungee;
    apply_common(weapon, scheme.common);
}

void parachute(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.parachute;
    apply_common(weapon, scheme.common);
    weapon.options = scheme.options;
}

void teleport(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.teleport;
    apply_common(weapon, scheme.common);
}

void holy_grenade(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.holy_grenade;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.first_shot.fuse_ms = scheme.fuse_seconds * 1000;
        settings.shots.first_shot.wind_percent = scheme.wind_percent;
    });
}

void flame_thrower(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.flame_thrower;
    apply_common(weapon, scheme.common);
    change_weapon_settings<FlameSettings>(weapon, [&](FlameSettings& settings) { settings.burst = scheme.burst; });
}

void petrol_bomb(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.petrol_bomb;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.fragments[fire_fragment::FLAMES] = scheme.flames;
        settings.shots.fragments[fire_fragment::LIFETIME_MS] = scheme.flame_lifetime_twentieths * 50;
        settings.shots.fragments[fire_fragment::SPREAD_MS] = 10000 / divisor(scheme.flame_spread_divisor);
    });
}

void skunk(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.skunk;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.second_shot.explosion_size = scheme.explosion_size;
        settings.shots.second_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.second_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.second_shot.fuse_ms = scheme.fuse_seconds * 1000;
        settings.shots.second_shot.gas_strength = scheme.gas_strength;
    });
}

void mad_cow(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.mad_cow;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
    });
}

void old_woman(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.old_woman;
    apply_common(weapon, scheme.common);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& settings) {
        settings.shots.first_shot.explosion_size = scheme.explosion_size;
        settings.shots.first_shot.explosion_push_percent = scheme.explosion_push_percent;
        settings.shots.first_shot.explosion_drop_percent = scheme.explosion_drop_percent;
        settings.shots.first_shot.fuse_ms = scheme.fuse_seconds * 1000;
    });
}

void select_worm(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.select_worm;
    apply_common(weapon, scheme.common);
}

void jet_pack(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.jet_pack;
    apply_common(weapon, scheme.common);
    set_byte(weapon.options, 0, scheme.fuel);
}

void lowgravity(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.low_gravity;
    apply_common(weapon, scheme.common);
}

void fastwalk(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.fast_walk;
    apply_common(weapon, scheme.common);
}

void lasersight(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.laser_sight;
    apply_common(weapon, scheme.common);
}

void invisibility(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.invisibility;
    apply_common(weapon, scheme.common);
}

void damagex2(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.damage_x2;
    apply_common(weapon, scheme.common);
}

void cratespy(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.crate_spy;
    apply_common(weapon, scheme.common);
}

void double_time(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.double_time;
    apply_common(weapon, scheme.common);
}

void crate_shower(WeaponDef& weapon, const WeaponParameters& parameters) {
    const auto& scheme = parameters.crate_shower;
    apply_common(weapon, scheme.common);
}

constexpr std::array<Settings, 50> PARAMETERS{{
    {Weapon::BAZOOKA, bazooka},
    {Weapon::HOMING_MISSILE, homing_missile},
    {Weapon::MORTAR, mortar},
    {Weapon::HOMING_PIGEON, homing_pigeon},
    {Weapon::SHEEP_LAUNCHER, sheep_launcher},
    {Weapon::GRENADE, grenade},
    {Weapon::CLUSTER_BOMB, cluster_bomb},
    {Weapon::BANANA_BOMB, banana_bomb},
    {Weapon::AXE, axe},
    {Weapon::SHOTGUN, shotgun},
    {Weapon::HANDGUN, handgun},
    {Weapon::UZI, uzi},
    {Weapon::MINIGUN, minigun},
    {Weapon::LONGBOW, longbow},
    {Weapon::FIRE_PUNCH, fire_punch},
    {Weapon::DRAGON_BALL, dragon_ball},
    {Weapon::KAMIKAZE, kamikaze},
    {Weapon::PROD, prod},
    {Weapon::DYNAMITE, dynamite},
    {Weapon::MINE, mine},
    {Weapon::SHEEP, sheep},
    {Weapon::SUPER_SHEEP, super_sheep},
    {Weapon::AQUA_SHEEP, aqua_sheep},
    {Weapon::MOLE_BOMB, mole_bomb},
    {Weapon::AIR_STRIKE, air_strike},
    {Weapon::NAPALM_STRIKE, napalm_strike},
    {Weapon::BLOW_TORCH, blow_torch},
    {Weapon::PNEUMATIC_DRILL, pneumatic_drill},
    {Weapon::GIRDER, girder},
    {Weapon::BASEBALL_BAT, baseball_bat},
    {Weapon::NINJA_ROPE, ninja_rope},
    {Weapon::BUNGEE, bungee},
    {Weapon::PARACHUTE, parachute},
    {Weapon::TELEPORT, teleport},
    {Weapon::HOLY_GRENADE, holy_grenade},
    {Weapon::FLAME_THROWER, flame_thrower},
    {Weapon::PETROL_BOMB, petrol_bomb},
    {Weapon::SKUNK, skunk},
    {Weapon::MAD_COW, mad_cow},
    {Weapon::OLD_WOMAN, old_woman},
    {Weapon::SELECT_WORM, select_worm},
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

// Every kind at most once.
static_assert([] {
    std::array<bool, WEAPON_COUNT> seen{};
    for (const Settings& settings : PARAMETERS) {
        const std::size_t index = weapon_index(settings.weapon);
        if (index >= WEAPON_COUNT || seen.at(index)) {
            return false;
        }
        seen.at(index) = true;
    }
    return true;
}());

}  // namespace

void apply_parameters(std::array<WeaponDef, WEAPON_COUNT>& weapons, const WeaponParameters& parameters) {
    for (const Settings& settings : PARAMETERS) {
        settings.apply(weapons[weapon_index(settings.weapon)], parameters);
    }
}

}  // namespace wh::sim::setup::weapon_defaults
