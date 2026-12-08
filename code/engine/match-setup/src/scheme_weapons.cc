// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/scheme_weapons.hh>

#include <control_steps.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::match_setup {

namespace {

// A weapon's four bytes: ammo, power, delay, crates.
constexpr std::size_t WEAPON_SIZE = 4;
constexpr std::int32_t MOST_POWER = 4;
constexpr std::int32_t MOST_DELAY = 9;
constexpr std::int32_t MOST_CRATES = 5;
constexpr std::array<std::int32_t, WEAPON_VALUES.size()> MOST_VALUES{INFINITE_AMMO, MOST_POWER, MOST_DELAY,
                                                                     MOST_CRATES};
// The team weapons are the window's last eight.
constexpr std::size_t FIRST_TEAM_WEAPON = WINDOW_WEAPON_COUNT - assets::TEAM_WEAPON_COUNT;
constexpr std::size_t TEAM_WEAPONS_OFFSET = std::to_underlying(assets::SchemeOption::TEAM_WEAPONS);
constexpr std::size_t SUPER_WEAPONS_OFFSET = std::to_underlying(assets::SchemeOption::SUPER_WEAPONS);

std::size_t value_offset(std::size_t first, std::size_t weapon, WeaponValue value) {
    return first + (WEAPON_SIZE * weapon) + std::to_underlying(value);
}

std::size_t weapon_offset(assets::SchemeWeapon weapon, WeaponValue value) {
    return value_offset(assets::SCHEME_WEAPONS_OFFSET, std::to_underlying(weapon), value);
}

std::size_t super_weapon_offset(assets::SchemeSuperWeapon weapon, WeaponValue value) {
    return value_offset(assets::SCHEME_SUPER_WEAPONS_OFFSET, std::to_underlying(weapon), value);
}

// Ammo, power and delay are signed; the crates' chance isn't.
std::int32_t read_byte(ConstSchemeBytes body, std::size_t offset, WeaponValue value) {
    const std::uint8_t byte = body[offset];
    return value == WeaponValue::CRATES ? std::int32_t{byte} : std::int32_t{static_cast<std::int8_t>(byte)};
}

std::int32_t read_value(ConstSchemeBytes body, std::size_t offset, WeaponValue value) {
    return std::clamp(read_byte(body, offset, value), 0, most_weapon_value(value));
}

void step_value(SchemeBytes body, std::size_t offset, WeaponValue value, StepWay way, StepEnds ends) {
    const auto count = static_cast<std::size_t>(most_weapon_value(value)) + 1;
    const auto at = static_cast<std::size_t>(read_value(body, offset, value));
    body[offset] = static_cast<std::uint8_t>(steps::step_index(at, count, way, ends));
}

void switch_byte(SchemeBytes body, std::size_t offset) { body[offset] = body[offset] == 0 ? 1 : 0; }

}  // namespace

std::int32_t most_weapon_value(WeaponValue value) { return MOST_VALUES.at(std::to_underlying(value)); }

bool has_weapon_bar(assets::SchemeWeapon weapon) { return std::to_underlying(weapon) < WINDOW_WEAPON_COUNT; }

std::int32_t weapon_value(ConstSchemeBytes body, assets::SchemeWeapon weapon, WeaponValue value) {
    const std::size_t offset = weapon_offset(weapon, value);
    return has_weapon_bar(weapon) ? read_value(body, offset, value) : read_byte(body, offset, value);
}

std::int32_t super_weapon_value(ConstSchemeBytes body, assets::SchemeSuperWeapon weapon, WeaponValue value) {
    return read_value(body, super_weapon_offset(weapon, value), value);
}

void step_weapon_value(SchemeBytes body, assets::SchemeWeapon weapon, WeaponValue value, StepWay way, StepEnds ends) {
    if (has_weapon_bar(weapon)) {
        step_value(body, weapon_offset(weapon, value), value, way, ends);
    }
}

void step_super_weapon_value(SchemeBytes body, assets::SchemeSuperWeapon weapon, WeaponValue value, StepWay way,
                             StepEnds ends) {
    step_value(body, super_weapon_offset(weapon, value), value, way, ends);
}

bool weapon_bar_on(ConstSchemeBytes body, assets::SchemeWeapon weapon) {
    return has_weapon_bar(weapon) && (std::to_underlying(weapon) < FIRST_TEAM_WEAPON || team_weapons_allowed(body));
}

bool team_weapons_allowed(ConstSchemeBytes body) { return body[TEAM_WEAPONS_OFFSET] != 0; }

bool super_weapons_allowed(ConstSchemeBytes body) { return body[SUPER_WEAPONS_OFFSET] != 0; }

void switch_team_weapons(SchemeBytes body) { switch_byte(body, TEAM_WEAPONS_OFFSET); }

void switch_super_weapons(SchemeBytes body) { switch_byte(body, SUPER_WEAPONS_OFFSET); }

}  // namespace wh::match_setup
