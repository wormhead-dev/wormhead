// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/weapon_names.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/team.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <string_view>

using wh::app::scheme_weapon_name;
using wh::app::scheme_weapon_of;
using wh::app::super_weapon_name;
using wh::assets::SchemeSuperWeapon;
using wh::assets::SchemeWeapon;
using wh::assets::TeamWeapon;

TEST_CASE("the scheme's weapons and super weapons have the names the pages give them", "[app]") {
    CHECK(scheme_weapon_name(SchemeWeapon::BAZOOKA) == "Bazooka");
    CHECK(scheme_weapon_name(SchemeWeapon::HOLY_GRENADE) == "Holy Hand Grenade");
    CHECK(scheme_weapon_name(SchemeWeapon::MOLE_BOMB) == "Mole Bomb");
    CHECK(scheme_weapon_name(SchemeWeapon::DAMAGE_X2) == "Damage x2");
    CHECK(super_weapon_name(SchemeSuperWeapon::FREEZE) == "Freeze");
    CHECK(super_weapon_name(SchemeSuperWeapon::ARMAGEDDON) == "Armageddon");
}

TEST_CASE("a team's own weapon is the scheme's weapon of its name", "[app]") {
    constexpr std::array<std::string_view, wh::assets::TEAM_WEAPON_COUNT> NAMES{
        "Flame Thrower",  "Mole Bomb", "Old Woman",         "Homing Pigeon",
        "Sheep Launcher", "Mad Cow",   "Holy Hand Grenade", "Super Sheep",
    };
    for (std::size_t index = 0; index < NAMES.size(); ++index) {
        CAPTURE(index);
        CHECK(scheme_weapon_name(scheme_weapon_of(static_cast<TeamWeapon>(index))) == NAMES.at(index));
    }

    CHECK(scheme_weapon_of(TeamWeapon::HOLY_GRENADE) == SchemeWeapon::HOLY_GRENADE);
}
