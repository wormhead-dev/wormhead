// SPDX-License-Identifier: GPL-3.0-or-later
#include <weapons/traits.hh>
#include <weapons/weapon_settings.hh>

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <utility>

using namespace wh::sim;

namespace {

WeaponDef weapon_of(AimStyle aim_style, std::int32_t type, std::int32_t options) {
    WeaponDef weapon{};
    weapon.aim_style = aim_style;
    weapon.type = type;
    weapon.options = options;
    return weapon;
}

// A charged weapon (aim style 1, options 3) reads its launch: whether its
// power is fixed, its shot and the kind of its second shot. A shot holds its
// fuse, its detonation, its flight and its bounce.
WeaponDef charged() { return weapon_of(AimStyle::AIMED, 0, 3); }

// Changes a charged or dropped weapon's shots.
template <typename Change>
void change_shots(WeaponDef& weapon, Change change) {
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& launch) { change(launch.shots); });
}

// Changes the shots a strike drops.
template <typename Change>
void change_drops(WeaponDef& weapon, Change change) {
    change_strike_settings(weapon, [&](AirStrikeWeapon& strike) {
        ShotSet shots = drop_shots(strike);
        change(shots);
        strike.drop_settings = std::bit_cast<decltype(strike.drop_settings)>(shots);
    });
}

}  // namespace

TEST_CASE("a definition is read from its options on, and a strike from its type on", "[traits]") {
    WeaponDef weapon = weapon_of(AimStyle::TARGETED, 7, -2);
    weapon.parameter = 5;
    weapon.launch_data.back() = 0x12;
    const NuclearTestSettings settings = weapon_settings<NuclearTestSettings>(weapon);
    CHECK(settings.water_rise == -2);
    CHECK(settings.poison == 5);
    const AirStrikeWeapon strike = strike_settings(weapon);
    CHECK(strike.type == 7);
    CHECK(strike.one_by_one == -2);
    CHECK(strike.drops == 5);

    // A write changes only the layout's words.
    set_weapon_settings(weapon, NuclearTestSettings{.water_rise = 1, .poison = 2});
    CHECK(weapon.options == 1);
    CHECK(weapon.parameter == 2);
    CHECK(weapon.type == 7);
    CHECK(weapon.launch_data.back() == 0x12);
}

TEST_CASE("a charged weapon reads its launch only with options 3", "[traits]") {
    // All zero: the launch's flag is clear and its shot's fuse is 0, so the
    // fuse shows.
    const WeaponTraits traits = weapon_traits(charged());
    CHECK(traits.charges_power == 1);
    CHECK(traits.shows_fuse == 1);
    CHECK(traits.detonates == 0);
    CHECK(traits.aims_at_point == 0);
    CHECK(traits.shows_bounce == 0);
    CHECK(traits.uses_cursor == 0);
    CHECK(weapon_traits(weapon_of(AimStyle::AIMED, 0, 2)) == WeaponTraits{});
}

TEST_CASE("a shot shows its fuse and bounce, and may aim at a point", "[traits]") {
    WeaponDef weapon = charged();
    change_shots(weapon, [](ShotSet& shots) {
        shots.fixed_power_percent = 1;
        shots.first_shot.fuse_ms = 3;
        shots.first_shot.detonation = Detonation::EXPLODES;
        shots.first_shot.flight = Flight::HOMING;
    });
    WeaponTraits traits = weapon_traits(weapon);
    CHECK(traits == WeaponTraits{.aims_at_point = 1, .detonates = 1});

    // Ballistic shots and flight 5 show the bounce while it is 0.
    for (const Flight flight : {Flight::BALLISTIC, Flight::UNKNOWN_5}) {
        INFO("flight " << static_cast<int>(flight));
        WeaponDef bouncing = charged();
        change_shots(bouncing, [&](ShotSet& shots) {
            shots.fixed_power_percent = 1;
            shots.first_shot.fuse_ms = 3;
            shots.first_shot.flight = flight;
        });
        CHECK(weapon_traits(bouncing) == WeaponTraits{.shows_bounce = 1});
        change_shots(bouncing, [](ShotSet& shots) { shots.first_shot.bounce_percent = 4; });
        CHECK(weapon_traits(bouncing) == WeaponTraits{});
    }

    // Any other flight shows neither.
    change_shots(weapon, [](ShotSet& shots) {
        shots.first_shot.detonation = Detonation::NONE;
        shots.first_shot.flight = Flight::WALKING;
    });
    CHECK(weapon_traits(weapon) == WeaponTraits{});
}

TEST_CASE("a launch's second shot is read for its kinds 1 and 3", "[traits]") {
    // The first shot has a fuse; the second shows it and aims at a point.
    WeaponDef weapon = charged();
    change_shots(weapon, [](ShotSet& shots) {
        shots.fixed_power_percent = 1;
        shots.first_shot.fuse_ms = 3;
        shots.second_shot.flight = Flight::HOMING;
    });

    for (const Fragments second : {Fragments::SECOND_SHOTS, Fragments::UNKNOWN_3}) {
        INFO("fragments " << static_cast<int>(second));
        change_shots(weapon, [&](ShotSet& shots) { shots.fragments[0] = std::to_underlying(second); });
        CHECK(weapon_traits(weapon) == WeaponTraits{.shows_fuse = 1, .aims_at_point = 1});
    }

    change_shots(weapon, [](ShotSet& shots) { shots.fragments[0] = std::to_underlying(Fragments::FIRE); });
    CHECK(weapon_traits(weapon) == WeaponTraits{});
}

TEST_CASE("a weapon of aim style 2 aims at a target unless its type is 0", "[traits]") {
    CHECK(weapon_traits(weapon_of(AimStyle::PLACED, 1, 0)) == WeaponTraits{.aims_at_target = 1});
    CHECK(weapon_traits(weapon_of(AimStyle::PLACED, 0, 0)) == WeaponTraits{});
    // Dropped (options 2), it reads its launch too.
    CHECK(weapon_traits(weapon_of(AimStyle::PLACED, 0, 2)) == WeaponTraits{.shows_fuse = 1, .charges_power = 1});
}

TEST_CASE("a cursor weapon aims at a point, or with a direction when its drops move across", "[traits]") {
    WeaponDef weapon = weapon_of(AimStyle::TARGETED, 0, 0);
    CHECK(weapon_traits(weapon) == WeaponTraits{.aims_at_point = 1, .uses_cursor = 1});
    change_strike_settings(weapon, [](AirStrikeWeapon& strike) { strike.drop_speed = 1; });
    CHECK(weapon_traits(weapon) == WeaponTraits{.aims_with_direction = 1, .uses_cursor = 1});
    // A strike that drops shots reads their launch.
    change_strike_settings(weapon, [](AirStrikeWeapon& strike) { strike.drop = AirStrikeDrop::SHOTS; });
    change_drops(weapon, [](ShotSet& shots) { shots.first_shot.fuse_ms = 5; });
    CHECK(weapon_traits(weapon) == WeaponTraits{.aims_with_direction = 1, .charges_power = 1, .uses_cursor = 1});
    change_drops(weapon, [](ShotSet& shots) {
        shots.fixed_power_percent = 1;
        shots.first_shot.flight = Flight::HOMING;
    });
    CHECK(weapon_traits(weapon) == WeaponTraits{.aims_at_point = 1, .aims_with_direction = 1, .uses_cursor = 1});
}

TEST_CASE("a weapon used at once takes the cursor for types 10 and 17", "[traits]") {
    for (const std::int32_t type : {10, 17}) {
        INFO("type " << type);
        CHECK(weapon_traits(weapon_of(AimStyle::IN_PLACE, type, 0)) ==
              WeaponTraits{.aims_at_point = 1, .uses_cursor = 1});
    }

    CHECK(weapon_traits(weapon_of(AimStyle::IN_PLACE, 11, 0)) == WeaponTraits{});
    // Other aim styles have no traits.
    CHECK(weapon_traits(weapon_of(AimStyle::NONE, 10, 3)) == WeaponTraits{});
    CHECK(weapon_traits(weapon_of(static_cast<AimStyle>(5), 10, 3)) == WeaponTraits{});
}

TEST_CASE("the super weapons, with the Select Worm by the match's flag", "[traits]") {
    for (const Weapon weapon :
         {Weapon::EARTH_QUAKE, Weapon::SUICIDE_BOMBER, Weapon::POSTAL_STRIKE, Weapon::MINE_STRIKE,
          Weapon::MOLE_SQUADRON, Weapon::BRIDGEKIT, Weapon::SCALES, Weapon::SUPER_BANANA, Weapon::SALLY_ARMY,
          Weapon::MB_BOMB, Weapon::MING_VASE, Weapon::SHEEP_STRIKE, Weapon::CARPET_BOMB, Weapon::DONKEY,
          Weapon::NUCLEAR_BOMB, Weapon::ARMAGEDDON, Weapon::FREEZE, Weapon::MAGIC_BULLET}) {
        INFO("weapon " << std::to_underlying(weapon));
        CHECK(super_weapon(weapon, false));
    }

    for (const Weapon weapon :
         {Weapon::NONE, Weapon::BAZOOKA, Weapon::AXE, Weapon::SHOTGUN, Weapon::NAPALM_STRIKE, Weapon::BLOW_TORCH,
          Weapon::TELEPORT, Weapon::SURRENDER, Weapon::JET_PACK, Weapon::CRATE_SHOWER, static_cast<Weapon>(-1)}) {
        INFO("weapon " << std::to_underlying(weapon));
        CHECK_FALSE(super_weapon(weapon, true));
    }

    CHECK(super_weapon(Weapon::SELECT_WORM, true));
    CHECK_FALSE(super_weapon(Weapon::SELECT_WORM, false));
}

TEST_CASE("the two lists of weapons WA.exe keeps for its traits", "[traits]") {
    for (const Weapon weapon :
         {Weapon::HOMING_PIGEON, Weapon::SHEEP_LAUNCHER, Weapon::SHEEP, Weapon::SUPER_SHEEP, Weapon::AQUA_SHEEP,
          Weapon::MOLE_BOMB, Weapon::MOLE_SQUADRON, Weapon::SALLY_ARMY, Weapon::MB_BOMB, Weapon::SKUNK,
          Weapon::SHEEP_STRIKE, Weapon::MAD_COW, Weapon::OLD_WOMAN, Weapon::DONKEY}) {
        INFO("weapon " << std::to_underlying(weapon));
        CHECK(weapon_stat_group_a(weapon));
    }

    for (const Weapon weapon :
         {Weapon::NONE, Weapon::MORTAR, Weapon::GRENADE, Weapon::MINE, Weapon::AIR_STRIKE, Weapon::MINE_STRIKE,
          Weapon::BLOW_TORCH, Weapon::FLAME_THROWER, Weapon::PETROL_BOMB, Weapon::MING_VASE, Weapon::CARPET_BOMB,
          Weapon::NUCLEAR_BOMB, static_cast<Weapon>(-1)}) {
        INFO("weapon " << std::to_underlying(weapon));
        CHECK_FALSE(weapon_stat_group_a(weapon));
    }

    for (const Weapon weapon :
         {Weapon::NAPALM_STRIKE, Weapon::FLAME_THROWER, Weapon::PETROL_BOMB, Weapon::SHEEP_STRIKE}) {
        INFO("weapon " << std::to_underlying(weapon));
        CHECK(weapon_stat_group_b(weapon));
    }

    for (const Weapon weapon :
         {Weapon::NONE, Weapon::AIR_STRIKE, Weapon::POSTAL_STRIKE, Weapon::HOLY_GRENADE, Weapon::SALLY_ARMY,
          Weapon::MB_BOMB, Weapon::SKUNK, Weapon::MING_VASE, Weapon::CARPET_BOMB, static_cast<Weapon>(-1)}) {
        INFO("weapon " << std::to_underlying(weapon));
        CHECK_FALSE(weapon_stat_group_b(weapon));
    }
}
