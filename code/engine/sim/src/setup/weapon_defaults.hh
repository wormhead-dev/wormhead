// SPDX-License-Identifier: GPL-3.0-or-later
// The weapons' built-in definitions (weapon_defaults.cc) and the scheme's
// weapon settings laid over them (weapon_parameters.cc). build_weapon_table
// (weapon_table.cc) puts the two together.
#pragma once

#include <wh/sim/state/weapon_def.hh>
#include <wh/sim/state/weapon_parameters.hh>

#include <array>
#include <cstdint>

namespace wh::sim::setup::weapon_defaults {

// What the built-in definitions depend on.
struct Choices {
    bool mine_strike_mines_narrowed = false;             // Rules::mine_strike_mines_narrowed()
    bool missile_and_mortar_own_types = false;  // Rules::missile_and_mortar_own_types()
    bool sheep_launcher_flight_changed = false;         // Rules::sheep_launcher_flight_changed()
    bool older_control_rules = false;                  // SettingsBlock::control_rules below 2
    std::int32_t gun_range = 0;                        // the guns' reach, in pixels
};

// Every kind's built-in definition, over an empty table.
void fill_defaults(std::array<WeaponDef, WEAPON_COUNT>& weapons, const Choices& choose);

// The scheme's weapon parameters, over the built-in definitions.
void apply_parameters(std::array<WeaponDef, WEAPON_COUNT>& weapons, const WeaponParameters& parameters);

}  // namespace wh::sim::setup::weapon_defaults
