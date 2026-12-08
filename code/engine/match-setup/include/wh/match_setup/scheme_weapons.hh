// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::step_weapon_value -- the weapon options window of WA.exe
// 3.8.1, and how its bars step the scheme's weapons.
//
// The Ammo, Power, Delay and Crates tabs pick which byte of each weapon's four
// the bars show, and its range, which starts at 0: ammo to 10 (infinite),
// power to 4 (an index into five strengths, 2 = 100 %), delay to 9 turns,
// crates to 5. A click on a bar (the super weapons' bars too) adds 1, a right
// click takes 1 away; the bar's notification says whether the value goes round
// at the ends or stops there.
//
// The window has a bar for each of the scheme's weapons from the Bazooka to
// the Mole Bomb; the last eight, from the Flame Thrower, are the team weapons,
// whose bars are off while Allow Special (scheme byte 0x22) is off. Allow
// Super (0x23) turns the super weapons on. The utilities after them, from the
// Jet Pack, have no bar here: the Jet Pack's power byte is its fuel, with a
// control of its own.
//
// Not traced in WA.exe, and WORMHEAD's own readings until they are:
// - a plain click goes round at the ends; which of the bar's senders asks
//   it to stop there isn't traced;
// - a byte past its tab's range reads, and steps, from the end of the
//   range. WA loads a scheme with a power of 5 or more (a nonstandard
//   power, assets::has_nonstandard_powers) and only warns, so this is a
//   case that comes up: a click on such a power goes round to 0;
// - the super weapons' bars stay on while Allow Super is off.
//
// Left out until they are traced: the five utilities' rows a team file
// unlocks, the Jet Pack's fuel, and the weapon toggles and special options
// a team file unlocks.
#pragma once

#include <wh/assets/game_files/scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::match_setup {

// The window's tabs: the byte of a weapon's four the bars show.
enum class WeaponValue : std::uint8_t {
    AMMO,
    POWER,
    DELAY,
    CRATES,
};

inline constexpr std::array WEAPON_VALUES{WeaponValue::AMMO, WeaponValue::POWER, WeaponValue::DELAY,
                                          WeaponValue::CRATES};

// The weapons the window has a bar for: the scheme's first 39, the Bazooka
// to the Mole Bomb.
inline constexpr std::size_t WINDOW_WEAPON_COUNT = 39;

// Ammo 10 is infinite.
inline constexpr std::int32_t INFINITE_AMMO = 10;

// The tab's highest value; every range starts at 0.
[[nodiscard]] std::int32_t most_weapon_value(WeaponValue value);

// Whether the window has a bar for the weapon.
[[nodiscard]] bool has_weapon_bar(assets::SchemeWeapon weapon);

// The weapon's value of the tab, read in its range. A weapon with no bar
// has no tab's range: it reads as its byte, signed but for the crates'.
[[nodiscard]] std::int32_t weapon_value(ConstSchemeBytes body, assets::SchemeWeapon weapon, WeaponValue value);
[[nodiscard]] std::int32_t super_weapon_value(ConstSchemeBytes body, assets::SchemeSuperWeapon weapon,
                                              WeaponValue value);

// The body after a step `way` of the weapon's value of the tab, going round
// at the ends or stopping there. A weapon with no bar is left as it is.
void step_weapon_value(SchemeBytes body, assets::SchemeWeapon weapon, WeaponValue value, StepWay way, StepEnds ends);
void step_super_weapon_value(SchemeBytes body, assets::SchemeSuperWeapon weapon, WeaponValue value, StepWay way,
                             StepEnds ends);

// Whether the window's bar of the weapon is on: off for a team weapon while
// Allow Special is off, and never on for a weapon with no bar.
[[nodiscard]] bool weapon_bar_on(ConstSchemeBytes body, assets::SchemeWeapon weapon);

// Allow Special (team weapons) and Allow Super, as their pictures show
// them, and turned the other way.
[[nodiscard]] bool team_weapons_allowed(ConstSchemeBytes body);
[[nodiscard]] bool super_weapons_allowed(ConstSchemeBytes body);
void switch_team_weapons(SchemeBytes body);
void switch_super_weapons(SchemeBytes body);

}  // namespace wh::match_setup
