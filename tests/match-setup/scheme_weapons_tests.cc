// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_weapons.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using wh::assets::SchemeSuperWeapon;
using wh::assets::SchemeWeapon;
using wh::match_setup::has_weapon_bar;
using wh::match_setup::INFINITE_AMMO;
using wh::match_setup::most_weapon_value;
using wh::match_setup::step_super_weapon_value;
using wh::match_setup::step_weapon_value;
using wh::match_setup::StepEnds;
using wh::match_setup::StepWay;
using wh::match_setup::super_weapon_value;
using wh::match_setup::super_weapons_allowed;
using wh::match_setup::switch_super_weapons;
using wh::match_setup::switch_team_weapons;
using wh::match_setup::team_weapons_allowed;
using wh::match_setup::weapon_bar_on;
using wh::match_setup::weapon_value;
using wh::match_setup::WEAPON_VALUES;
using wh::match_setup::WeaponValue;

namespace {

using Body = std::array<std::uint8_t, wh::assets::SCHEME_BODY_SIZE>;

constexpr std::size_t WEAPONS = 0x24;
constexpr std::size_t SUPER_WEAPONS = 0xD8;
constexpr std::size_t WEAPON_SIZE = 4;
constexpr std::size_t TEAM_WEAPONS = 0x22;
constexpr std::size_t SUPER_WEAPONS_ALLOWED = 0x23;

// The weapon's value after steps `way`, one each.
std::vector<std::int32_t> steps(Body& body, SchemeWeapon weapon, WeaponValue value, StepWay way, std::size_t count,
                                StepEnds ends = StepEnds::WRAP) {
    std::vector<std::int32_t> each;
    for (std::size_t step = 0; step < count; ++step) {
        step_weapon_value(body, weapon, value, way, ends);
        each.push_back(weapon_value(body, weapon, value));
    }

    return each;
}

}  // namespace

TEST_CASE("each tab's range starts at 0: ammo to infinite, power to 4, delay to 9 turns, crates to 5",
          "[match-setup]") {
    CHECK(most_weapon_value(WeaponValue::AMMO) == INFINITE_AMMO);
    CHECK(most_weapon_value(WeaponValue::POWER) == 4);
    CHECK(most_weapon_value(WeaponValue::DELAY) == 9);
    CHECK(most_weapon_value(WeaponValue::CRATES) == 5);
}

TEST_CASE("a weapon's four bytes are its ammo, power, delay and crates", "[match-setup]") {
    Body body{};
    // The Grenade, the fourth weapon.
    constexpr std::size_t GRENADE = WEAPONS + (WEAPON_SIZE * 3);
    body.at(GRENADE) = 7;
    body.at(GRENADE + 1) = 3;
    body.at(GRENADE + 2) = 2;
    body.at(GRENADE + 3) = 4;
    CHECK(weapon_value(body, SchemeWeapon::GRENADE, WeaponValue::AMMO) == 7);
    CHECK(weapon_value(body, SchemeWeapon::GRENADE, WeaponValue::POWER) == 3);
    CHECK(weapon_value(body, SchemeWeapon::GRENADE, WeaponValue::DELAY) == 2);
    CHECK(weapon_value(body, SchemeWeapon::GRENADE, WeaponValue::CRATES) == 4);
    CHECK(weapon_value(body, SchemeWeapon::BAZOOKA, WeaponValue::AMMO) == 0);

    // The super weapons' own 19 from 0xD8: the Super Banana is the second.
    body.at(SUPER_WEAPONS + WEAPON_SIZE) = 1;
    body.at(SUPER_WEAPONS + WEAPON_SIZE + 3) = 2;
    CHECK(super_weapon_value(body, SchemeSuperWeapon::SUPER_BANANA, WeaponValue::AMMO) == 1);
    CHECK(super_weapon_value(body, SchemeSuperWeapon::SUPER_BANANA, WeaponValue::CRATES) == 2);
}

TEST_CASE("a click adds one and a right click takes one away, going round at the ends or stopping there",
          "[match-setup]") {
    const WeaponValue value = GENERATE(Catch::Generators::from_range(WEAPON_VALUES));
    const std::int32_t most = most_weapon_value(value);
    Body body{};
    std::vector<std::int32_t> up;
    for (std::int32_t at = 1; at <= most; ++at) {
        up.push_back(at);
    }

    up.push_back(0);
    CHECK(steps(body, SchemeWeapon::MORTAR, value, StepWay::UP, up.size()) == up);
    CHECK(steps(body, SchemeWeapon::MORTAR, value, StepWay::DOWN, 2) == std::vector<std::int32_t>{most, most - 1});
    // Only the tab's byte moves.
    for (const WeaponValue other : WEAPON_VALUES) {
        if (other != value) {
            CHECK(weapon_value(body, SchemeWeapon::MORTAR, other) == 0);
        }
    }

    CHECK(weapon_value(body, SchemeWeapon::GRENADE, value) == 0);

    // Stopping, the value stays at either end.
    Body stops{};
    CHECK(steps(stops, SchemeWeapon::MORTAR, value, StepWay::DOWN, 1, StepEnds::STOP) == std::vector<std::int32_t>{0});
    std::vector<std::int32_t> to_most(up.begin(), up.end() - 1);
    to_most.push_back(most);
    CHECK(steps(stops, SchemeWeapon::MORTAR, value, StepWay::UP, up.size(), StepEnds::STOP) == to_most);
}

TEST_CASE("a byte past its tab's range reads, and steps, from the end of the range", "[match-setup]") {
    Body body{};
    // Ammo is signed: -1 reads as 0, and 50 as infinite.
    body.at(WEAPONS) = 0xFF;
    CHECK(weapon_value(body, SchemeWeapon::BAZOOKA, WeaponValue::AMMO) == 0);
    body.at(WEAPONS) = 50;
    CHECK(weapon_value(body, SchemeWeapon::BAZOOKA, WeaponValue::AMMO) == INFINITE_AMMO);
    step_weapon_value(body, SchemeWeapon::BAZOOKA, WeaponValue::AMMO, StepWay::UP, StepEnds::WRAP);
    CHECK(body.at(WEAPONS) == 0);
    body.at(WEAPONS) = 50;
    step_weapon_value(body, SchemeWeapon::BAZOOKA, WeaponValue::AMMO, StepWay::DOWN, StepEnds::WRAP);
    CHECK(body.at(WEAPONS) == 9);

    // A nonstandard power, as WA loads with a warning: 7 reads as 4, a click
    // goes round to 0 and a right click to 3.
    body.at(WEAPONS + 1) = 7;
    CHECK(weapon_value(body, SchemeWeapon::BAZOOKA, WeaponValue::POWER) == 4);
    step_weapon_value(body, SchemeWeapon::BAZOOKA, WeaponValue::POWER, StepWay::UP, StepEnds::WRAP);
    CHECK(body.at(WEAPONS + 1) == 0);
    body.at(WEAPONS + 1) = 7;
    step_weapon_value(body, SchemeWeapon::BAZOOKA, WeaponValue::POWER, StepWay::DOWN, StepEnds::WRAP);
    CHECK(body.at(WEAPONS + 1) == 3);
    body.at(WEAPONS + 1) = 7;
    step_weapon_value(body, SchemeWeapon::BAZOOKA, WeaponValue::POWER, StepWay::UP, StepEnds::STOP);
    CHECK(body.at(WEAPONS + 1) == 4);

    // The crates' chance isn't signed: 200 is past the last.
    body.at(WEAPONS + 3) = 200;
    CHECK(weapon_value(body, SchemeWeapon::BAZOOKA, WeaponValue::CRATES) == 5);
}

TEST_CASE("the super weapons' bars step as the others do", "[match-setup]") {
    Body body{};
    step_super_weapon_value(body, SchemeSuperWeapon::ARMAGEDDON, WeaponValue::DELAY, StepWay::DOWN, StepEnds::WRAP);
    CHECK(super_weapon_value(body, SchemeSuperWeapon::ARMAGEDDON, WeaponValue::DELAY) == 9);
    CHECK(body.at(SUPER_WEAPONS + (WEAPON_SIZE * 18) + 2) == 9);
    step_super_weapon_value(body, SchemeSuperWeapon::ARMAGEDDON, WeaponValue::DELAY, StepWay::UP, StepEnds::WRAP);
    CHECK(super_weapon_value(body, SchemeSuperWeapon::ARMAGEDDON, WeaponValue::DELAY) == 0);
}

TEST_CASE("the team weapons' bars are off while Allow Special is off, and the switches turn", "[match-setup]") {
    Body body{};
    CHECK_FALSE(team_weapons_allowed(body));
    CHECK_FALSE(weapon_bar_on(body, SchemeWeapon::FLAME_THROWER));
    CHECK_FALSE(weapon_bar_on(body, SchemeWeapon::MOLE_BOMB));
    CHECK(weapon_bar_on(body, SchemeWeapon::BASEBALL_BAT));

    switch_team_weapons(body);
    CHECK(body.at(TEAM_WEAPONS) == 1);
    CHECK(team_weapons_allowed(body));
    CHECK(weapon_bar_on(body, SchemeWeapon::FLAME_THROWER));
    CHECK(weapon_bar_on(body, SchemeWeapon::MOLE_BOMB));
    switch_team_weapons(body);
    CHECK(body.at(TEAM_WEAPONS) == 0);

    // Any byte but 0 is on, and turns off.
    body.at(SUPER_WEAPONS_ALLOWED) = 7;
    CHECK(super_weapons_allowed(body));
    switch_super_weapons(body);
    CHECK_FALSE(super_weapons_allowed(body));
    switch_super_weapons(body);
    CHECK(body.at(SUPER_WEAPONS_ALLOWED) == 1);
}

TEST_CASE("the utilities after the Mole Bomb have no bar: their bytes read as they are and steps leave them",
          "[match-setup]") {
    const SchemeWeapon utility = GENERATE(SchemeWeapon::JET_PACK, SchemeWeapon::LOW_GRAVITY, SchemeWeapon::DAMAGE_X2);
    CAPTURE(utility);
    CHECK_FALSE(has_weapon_bar(utility));
    CHECK(has_weapon_bar(SchemeWeapon::MOLE_BOMB));

    Body body{};
    CHECK_FALSE(weapon_bar_on(body, utility));
    switch_team_weapons(body);
    CHECK_FALSE(weapon_bar_on(body, utility));

    // The Jet Pack's power byte is its fuel: 30 stays 30.
    const auto power = WEAPONS + (WEAPON_SIZE * static_cast<std::size_t>(utility)) + 1;
    body.at(power) = 30;
    CHECK(weapon_value(body, utility, WeaponValue::POWER) == 30);
    step_weapon_value(body, utility, WeaponValue::POWER, StepWay::UP, StepEnds::WRAP);
    CHECK(body.at(power) == 30);
    body.at(power + 2) = 200;
    CHECK(weapon_value(body, utility, WeaponValue::CRATES) == 200);
}
