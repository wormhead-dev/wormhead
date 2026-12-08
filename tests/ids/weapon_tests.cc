// SPDX-License-Identifier: GPL-3.0-or-later
// wh::ids::Weapon: the kinds WA.exe numbers 0 to 70.
#include <wh/ids/weapon.hh>

#include <catch2/catch_test_macros.hpp>

#include <utility>

using wh::ids::Weapon;

TEST_CASE("a weapon kind is its place in WA.exe's weapon table", "[weapon]") {
    CHECK(std::to_underlying(Weapon::NONE) == 0);
    CHECK(std::to_underlying(Weapon::BAZOOKA) == 1);
    CHECK(std::to_underlying(Weapon::NINJA_ROPE) == 37);
    CHECK(wh::ids::weapon_index(Weapon::BAZOOKA) == 1);
    CHECK(wh::ids::weapon_index(Weapon::CRATE_SHOWER) == wh::ids::WEAPON_COUNT - 1);
}
