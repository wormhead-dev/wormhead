// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/scheme_weapons_page.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/ids/weapon.hh>
#include <wh/ids/weapon_icons.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_weapons.hh>
#include <wh/rmlui/page_values.hh>

#include <support/builtin_schemes_program.hh>
#include <support/weapon_icons_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

using wh::app::change_weapons;
using wh::app::lit_weapon;
using wh::app::scheme_weapons_values;
using wh::app::weapon_change;
using wh::app::weapon_icons;
using wh::app::weapon_value_chosen;
using wh::app::WeaponChange;
using wh::app::WeaponIcons;
using wh::app::WeaponStep;
using wh::app::WeaponSwitch;
using wh::assets::SchemeSuperWeapon;
using wh::assets::SchemeWeapon;
using wh::game::MatchScheme;
using wh::match_setup::StepEnds;
using wh::match_setup::StepWay;
using wh::match_setup::WeaponValue;
using wh::rmlui::PageField;
using wh::rmlui::PageFields;
using wh::rmlui::PageRows;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;

namespace {

PageValue text(std::string_view value) { return std::string(value); }

PageField field(std::string_view value) { return std::string(value); }

// The infinity sign in UTF-8.
constexpr std::string_view INFINITY_SIGN = "\xE2\x88\x9E";

const PageFields& tile(const PageValues& values, std::string_view list, std::size_t index) {
    return std::get<PageRows>(values.at(std::string(list))).at(index);
}

}  // namespace

TEST_CASE("the scheme's weapons show a tile each, with its icon and all four values, short and for the card", "[app]") {
    const MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    const PageValues values = scheme_weapons_values(scheme, WeaponValue::AMMO, "");
    CHECK(values.at("shown") == text("ammo"));
    CHECK(values.at("scheme_name") == text("Intermediate"));
    CHECK(values.at("back_hint") == text("Back to Match setup"));
    CHECK(scheme_weapons_values(scheme, WeaponValue::AMMO, "", true).at("back_hint") == text("Back to the lobby"));
    CHECK(std::get<PageRows>(values.at("weapons")).size() == wh::match_setup::WINDOW_WEAPON_COUNT);
    CHECK(std::get<PageRows>(values.at("super_weapons_tiles")).size() == wh::assets::SCHEME_SUPER_WEAPON_COUNT);

    const PageFields& bazooka = tile(values, "weapons", 0);
    CHECK(bazooka.at("id") == field("weapon-0"));
    CHECK(bazooka.at("name") == field("Bazooka"));
    CHECK(bazooka.at("action") == field("weapons:more:weapon-0"));
    CHECK(bazooka.at("less_action") == field("weapons:less:weapon-0"));
    CHECK(bazooka.at("on") == PageField(true));
    const std::int32_t ammo = wh::match_setup::weapon_value(scheme.bytes(), SchemeWeapon::BAZOOKA, WeaponValue::AMMO);
    CHECK(bazooka.at("ammo_tile") ==
          field(ammo == wh::match_setup::INFINITE_AMMO ? std::string(INFINITY_SIGN) : std::to_string(ammo)));
    CHECK(bazooka.at("icon") == field("picture:weapon-0"));
    for (const std::string_view key : {"ammo", "power", "delay", "crates"}) {
        CHECK(bazooka.contains(key));
        CHECK(bazooka.contains(std::format("{}_tile", key)));
    }

    CHECK(tile(values, "weapons", 38).at("name") == field("Mole Bomb"));
    CHECK(tile(values, "super_weapons_tiles", 18).at("id") == field("super-18"));
    CHECK(tile(values, "super_weapons_tiles", 18).at("name") == field("Armageddon"));
    CHECK(tile(values, "super_weapons_tiles", 18).at("icon") == field("picture:super-18"));
}

TEST_CASE("each value reads as the weapon window's bars", "[app]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    // The Grenade's ammo and delay stepped round to their ends.
    scheme.step_weapon(SchemeWeapon::GRENADE, WeaponValue::AMMO, StepWay::DOWN, StepEnds::WRAP);
    while (wh::match_setup::weapon_value(scheme.bytes(), SchemeWeapon::GRENADE, WeaponValue::AMMO) !=
           wh::match_setup::INFINITE_AMMO) {
        scheme.step_weapon(SchemeWeapon::GRENADE, WeaponValue::AMMO, StepWay::UP, StepEnds::WRAP);
    }

    while (wh::match_setup::weapon_value(scheme.bytes(), SchemeWeapon::GRENADE, WeaponValue::DELAY) != 1) {
        scheme.step_weapon(SchemeWeapon::GRENADE, WeaponValue::DELAY, StepWay::UP, StepEnds::WRAP);
    }

    const PageValues values = scheme_weapons_values(scheme, WeaponValue::AMMO, "");
    const PageFields& ammo = tile(values, "weapons", 3);
    CHECK(ammo.at("ammo_tile") == field(INFINITY_SIGN));
    CHECK(ammo.at("ammo") == field("Infinite"));
    CHECK(ammo.at("delay") == field("1 turn"));

    const PageValues power = scheme_weapons_values(scheme, WeaponValue::POWER, "");
    const std::int32_t strength =
        wh::match_setup::weapon_value(scheme.bytes(), SchemeWeapon::GRENADE, WeaponValue::POWER);
    CHECK(tile(power, "weapons", 3).at("power_tile") == field(std::to_string(strength + 1)));
    CHECK(tile(power, "weapons", 3).at("power") == field(std::format("{} of 5", strength + 1)));

    scheme.step_weapon(SchemeWeapon::GRENADE, WeaponValue::DELAY, StepWay::DOWN, StepEnds::WRAP);
    const PageValues delay = scheme_weapons_values(scheme, WeaponValue::DELAY, "");
    CHECK(tile(delay, "weapons", 3).at("delay") == field("None"));
    CHECK(tile(delay, "weapons", 3).at("delay_tile") == field("0"));
    scheme.step_weapon(SchemeWeapon::GRENADE, WeaponValue::DELAY, StepWay::DOWN, StepEnds::WRAP);
    const PageValues round = scheme_weapons_values(scheme, WeaponValue::DELAY, "");
    CHECK(tile(round, "weapons", 3).at("delay") == field("9 turns"));

    const PageValues crates = scheme_weapons_values(scheme, WeaponValue::CRATES, "");
    const std::int32_t chance =
        wh::match_setup::weapon_value(scheme.bytes(), SchemeWeapon::GRENADE, WeaponValue::CRATES);
    CHECK(tile(crates, "weapons", 3).at("crates") == field(std::format("{} of 5", chance)));
}

TEST_CASE("the team weapons' tiles are off, with no action, while Team weapons is off", "[app]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    if (wh::match_setup::team_weapons_allowed(scheme.bytes())) {
        scheme.switch_team_weapons();
    }

    const PageValues off = scheme_weapons_values(scheme, WeaponValue::AMMO, "");
    CHECK(off.at("team_weapons") == text("Off"));
    CHECK(tile(off, "weapons", 31).at("on") == PageField(false));
    CHECK(tile(off, "weapons", 31).at("action") == field(""));
    CHECK(tile(off, "weapons", 31).at("less_action") == field(""));
    CHECK(tile(off, "weapons", 30).at("on") == PageField(true));

    // A step of an off tile changes nothing.
    const MatchScheme before = scheme;
    const WeaponChange step = WeaponStep{.tile = SchemeWeapon::SUPER_SHEEP, .way = StepWay::DOWN};
    CHECK_FALSE(change_weapons(scheme, step, WeaponValue::AMMO));
    CHECK(scheme == before);

    // Lit, an off tile says so; another tile, or a switch, doesn't.
    const PageValues lit_off = scheme_weapons_values(scheme, WeaponValue::AMMO, "weapon-31");
    CHECK(lit_off.at("about") == text("weapon-31"));
    CHECK(lit_off.at("lit_off") == PageValue(true));
    for (const std::string_view lit : {"weapon-30", "super-0", "team-weapons", ""}) {
        CAPTURE(lit);
        const PageValues values = scheme_weapons_values(scheme, WeaponValue::AMMO, lit);
        CHECK(values.at("about") == text(lit));
        CHECK(values.at("lit_off") == PageValue(false));
    }

    CHECK(change_weapons(scheme, WeaponSwitch::TEAM_WEAPONS, WeaponValue::AMMO));
    CHECK(scheme_weapons_values(scheme, WeaponValue::AMMO, "weapon-31").at("lit_off") == PageValue(false));
    const PageValues on = scheme_weapons_values(scheme, WeaponValue::AMMO, "");
    CHECK(on.at("team_weapons") == text("On"));
    CHECK(tile(on, "weapons", 31).at("on") == PageField(true));
    CHECK(change_weapons(scheme, step, WeaponValue::AMMO));
    CHECK(scheme != before);

    const bool super = wh::match_setup::super_weapons_allowed(scheme.bytes());
    CHECK(change_weapons(scheme, WeaponSwitch::SUPER_WEAPONS, WeaponValue::AMMO));
    CHECK(scheme_weapons_values(scheme, WeaponValue::AMMO, "").at("super_weapons") == text(super ? "Off" : "On"));
}

TEST_CASE("a tile's press steps its chosen value up, Y the lit tile's up and X its down", "[app]") {
    CHECK(weapon_change("weapons:more:weapon-3", "") ==
          WeaponChange{WeaponStep{.tile = SchemeWeapon::GRENADE, .way = StepWay::UP}});
    CHECK(weapon_change("weapons:more:super-18", "") ==
          WeaponChange{WeaponStep{.tile = SchemeSuperWeapon::ARMAGEDDON, .way = StepWay::UP}});
    CHECK(weapon_change("weapons:more", "super-18") ==
          WeaponChange{WeaponStep{.tile = SchemeSuperWeapon::ARMAGEDDON, .way = StepWay::UP}});
    CHECK(weapon_change("weapons:less", "weapon-38") ==
          WeaponChange{WeaponStep{.tile = SchemeWeapon::MOLE_BOMB, .way = StepWay::DOWN}});
    // A right click names its tile, whichever is lit.
    CHECK(weapon_change("weapons:less:super-0", "weapon-38") ==
          WeaponChange{WeaponStep{.tile = SchemeSuperWeapon::FREEZE, .way = StepWay::DOWN}});
    CHECK(weapon_change("weapons:team", "") == WeaponChange{WeaponSwitch::TEAM_WEAPONS});
    CHECK(weapon_change("weapons:super", "weapon-1") == WeaponChange{WeaponSwitch::SUPER_WEAPONS});

    // Y or X on a switch, or a tile that isn't one, is nothing.
    const std::string_view lit = GENERATE("team-weapons", "weapon-39", "super-19", "weapon-", "weapon-1x", "");
    CAPTURE(lit);
    CHECK_FALSE(weapon_change("weapons:more", lit).has_value());
    CHECK_FALSE(weapon_change("weapons:less", lit).has_value());
    CHECK_FALSE(weapon_change(std::string("weapons:more:") + std::string(lit), "").has_value());
    CHECK_FALSE(weapon_change(std::string("weapons:less:") + std::string(lit), "weapon-1").has_value());
    CHECK_FALSE(weapon_change("rule:wins:up", "weapon-1").has_value());

    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    const MatchScheme before = scheme;
    CHECK(
        change_weapons(scheme, WeaponStep{.tile = SchemeSuperWeapon::FREEZE, .way = StepWay::UP}, WeaponValue::CRATES));
    CHECK(wh::match_setup::super_weapon_value(scheme.bytes(), SchemeSuperWeapon::FREEZE, WeaponValue::CRATES) ==
          wh::match_setup::super_weapon_value(before.bytes(), SchemeSuperWeapon::FREEZE, WeaponValue::CRATES) + 1);
}

TEST_CASE("a click on a value's key chooses it, a middle click on a tile the next one, and Show either way", "[app]") {
    const WeaponValue shown = GENERATE(Catch::Generators::from_range(wh::match_setup::WEAPON_VALUES));
    const PageValues values = scheme_weapons_values(MatchScheme(wh::assets::test::made_builtin_schemes()), shown, "");
    const std::string& key = std::get<std::string>(values.at("shown"));
    CHECK(weapon_value_chosen(std::format("weapons:show:{}", key), WeaponValue::AMMO) == shown);
    CHECK_FALSE(weapon_value_chosen("weapons:show:size", shown).has_value());
    CHECK_FALSE(weapon_value_chosen("rules:group:game", shown).has_value());

    // The next value, going round from Crates to Ammo, and the one before,
    // from Ammo to Crates.
    const auto at = static_cast<std::size_t>(std::to_underlying(shown));
    const auto& all = wh::match_setup::WEAPON_VALUES;
    CHECK(weapon_value_chosen("weapons:next-value", shown) == all.at((at + 1) % all.size()));
    CHECK(weapon_value_chosen("weapons:previous-value", shown) == all.at((at + all.size() - 1) % all.size()));
}

TEST_CASE(
    "the lit control is the tile, switch or Show with the focus, none for another control, and stays while none "
    "has it",
    "[app]") {
    CHECK(lit_weapon("weapon-3", "weapon-2") == "weapon-3");
    CHECK(lit_weapon("super-18", "") == "super-18");
    CHECK(lit_weapon("team-weapons", "weapon-2") == "team-weapons");
    CHECK(lit_weapon("super-weapons", "weapon-2") == "super-weapons");
    CHECK(lit_weapon("weapon-show", "weapon-2") == "weapon-show");
    CHECK(lit_weapon("tab-game", "weapon-2").empty());
    CHECK(lit_weapon("weapon-39", "weapon-2").empty());
    CHECK(lit_weapon("", "weapon-2") == "weapon-2");
}

TEST_CASE("the tiles' icons are WA.exe's, named by their tiles, and none with one missing", "[app]") {
    using wh::assets::test::WEAPON_ICON_COLOUR;
    using wh::assets::test::WEAPON_ICON_PIXELS;
    using wh::assets::test::weapon_icons_program;
    constexpr std::size_t ALL = wh::match_setup::WINDOW_WEAPON_COUNT + wh::assets::SCHEME_SUPER_WEAPON_COUNT;
    constexpr std::size_t RGBA = 4;

    const WeaponIcons all = weapon_icons(weapon_icons_program());
    CHECK(all.read == ALL);
    REQUIRE(all.pictures.size() == ALL);
    CHECK(all.pictures.front().first == "weapon-0");
    CHECK(all.pictures.at(wh::match_setup::WINDOW_WEAPON_COUNT - 1).first == "weapon-38");
    CHECK(all.pictures.at(wh::match_setup::WINDOW_WEAPON_COUNT).first == "super-0");
    CHECK(all.pictures.back().first == "super-18");
    const wh::rmlui::Picture& bazooka = all.pictures.front().second;
    CHECK(bazooka.width == WEAPON_ICON_PIXELS);
    CHECK(bazooka.height == WEAPON_ICON_PIXELS);
    REQUIRE(bazooka.rgba.size() == static_cast<std::size_t>(WEAPON_ICON_PIXELS * WEAPON_ICON_PIXELS) * RGBA);
    CHECK(bazooka.rgba[0] == WEAPON_ICON_COLOUR.red);
    CHECK(bazooka.rgba[1] == WEAPON_ICON_COLOUR.green);
    CHECK(bazooka.rgba[2] == WEAPON_ICON_COLOUR.blue);

    // One missing, or no program: no tile shows one.
    const WeaponIcons one_missing =
        weapon_icons(weapon_icons_program(wh::ids::weapon_icon_resource(wh::ids::Weapon::BAZOOKA)));
    CHECK(one_missing.read == ALL - 1);
    CHECK(one_missing.pictures.empty());
    const WeaponIcons none = weapon_icons({});
    CHECK(none.read == 0);
    CHECK(none.pictures.empty());
}

TEST_CASE("lit_tile is true only for an enabled weapon or super-weapon tile", "[app]") {
    MatchScheme scheme(wh::assets::test::made_builtin_schemes());
    CHECK(scheme_weapons_values(scheme, WeaponValue::AMMO, "weapon-0").at("lit_tile") == PageValue{true});
    CHECK(scheme_weapons_values(scheme, WeaponValue::AMMO, "super-0").at("lit_tile") == PageValue{true});
    CHECK(scheme_weapons_values(scheme, WeaponValue::AMMO, "team-weapons").at("lit_tile") == PageValue{false});
    CHECK(scheme_weapons_values(scheme, WeaponValue::AMMO, "super-weapons").at("lit_tile") == PageValue{false});
    CHECK(scheme_weapons_values(scheme, WeaponValue::AMMO, "weapon-show").at("lit_tile") == PageValue{false});
    CHECK(scheme_weapons_values(scheme, WeaponValue::AMMO, "").at("lit_tile") == PageValue{false});

    // Team weapons starts off in the test built-in scheme, then switches on.
    CHECK(scheme_weapons_values(scheme, WeaponValue::AMMO, "weapon-35").at("lit_tile") == PageValue{false});
    scheme.switch_team_weapons();
    CHECK(scheme_weapons_values(scheme, WeaponValue::AMMO, "weapon-35").at("lit_tile") == PageValue{true});
}
