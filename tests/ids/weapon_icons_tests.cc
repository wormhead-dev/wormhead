// SPDX-License-Identifier: GPL-3.0-or-later
// wh::ids::weapon_icon_resource: the Weapon Options screen's icons by kind.
#include <wh/ids/weapon.hh>
#include <wh/ids/weapon_icons.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>

using wh::ids::Weapon;
using wh::ids::weapon_icon_resource;

TEST_CASE("a weapon's icon is the resource of its tile on the Weapon Options screen", "[weapon]") {
    CHECK(weapon_icon_resource(Weapon::BAZOOKA) == std::optional<std::uint16_t>(std::uint16_t{139}));
    CHECK(weapon_icon_resource(Weapon::OLD_WOMAN) == std::optional<std::uint16_t>(std::uint16_t{135}));
    CHECK(weapon_icon_resource(Weapon::MAGIC_BULLET) == std::optional<std::uint16_t>(std::uint16_t{348}));
    // The screen's 58 tiles; the rest have none.
    CHECK(std::ranges::count_if(wh::ids::WEAPON_ICON_RESOURCES,
                                [](std::uint16_t resource) { return resource != wh::ids::NO_WEAPON_ICON; }) == 58);
    for (const Weapon kind : {Weapon::NONE, Weapon::AQUA_SHEEP, Weapon::SKIP_GO, Weapon::SURRENDER, Weapon::JET_PACK,
                              Weapon::CRATE_SHOWER}) {
        CHECK_FALSE(weapon_icon_resource(kind).has_value());
    }
}
