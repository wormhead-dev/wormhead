// SPDX-License-Identifier: GPL-3.0-or-later
// The weapon table the setup's last pass builds (docs/design/setup.md, 4.7):
// the 71 weapon definitions from their built-in values and the scheme's
// weapon parameters, and which weapons the match makes available. Building
// it also edits the settings block (the alliances' rows and two divisors)
// and two values of the match.
#pragma once

#include <wh/sim/setup/setup_stop.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>

#include <cstdint>
#include <expected>

namespace wh::sim::setup {

// What the weapon's availability answers for a weapon kind.
enum class WeaponAvailability : std::int32_t {
    // From logic 42, on a map with a border, a weapon whose definition leaves
    // `defined` clear while the scheme sets
    // SettingsBlock::undefined_weapons_cleared.
    BLOCKED_BY_BORDER = -2,
    // From logic 42, a super weapon while the scheme leaves them out
    // (SettingsBlock::super_weapons_available).
    SUPER_WEAPONS_OFF = -1,
    WITHHELD = 0,
    AVAILABLE = 1,
};

// The weapon table's build on the match as the setup's last pass has it at
// its call: after the map border (the border latch) and before the match's
// reset, so the participant rule that withholds a sheep (set from the
// match's reset) is still as the match's start left it. In order it
// - fills every kind's built-in definition (setup/weapon_defaults.cc in
//   wh-sim's sources): the guns' reach is 0x7FFF from logic 50, else the
//   map's width;
// - below logic -1, copies the Sheep's definition from its parameter on
//   into setup.sheep_copy;
// - sets the scheme's weapon parameters in the definitions
//   (setup/weapon_parameters.cc): first, a zero flame spread divisor (the
//   Napalm Strike's and the Petrol Bomb's) becomes 1 in the settings block, and below logic 52 the match's
//   state becomes 6 (the game also shows a message, which the simulation
//   does not keep); last, with SettingsBlock::weapons_kept every weapon from
//   kind 1 is kept for the next turn;
// - in each alliance's rows, with SettingsBlock::withholds_super_sheep moves
//   the Super Sheep's ammunition to the Aqua Sheep (an assignment below
//   logic 10, a 16-bit sum from 10), else clears the Aqua Sheep's;
// - with SettingsBlock::round_ends_with_turn and
//   SettingsBlock::shots_keep_turn sets the shot limit of the Shotgun and
//   Longbow;
// - from logic -1, copies the Sheep's definition then, and in either case
//   sets the copy's first shot's layers to 126 and its detonation to 0;
// - sets the crate weight of every super weapon;
// - and for each kind 1..70 not available clears its crate weight, and for
//   WITHHELD clears its ammunition and delays in all six alliance rows, or
//   for BLOCKED_BY_BORDER sets the delays to -1 (from logic 406 only where
//   they are not negative).
// Writes match.setup.weapons, match.setup.sheep_copy and possibly
// match.data.random.game_state; reads match.setup's map width, border latch,
// Select Worm rule and withheld sheep. The alliance rows are written past the
// sixth as the game does, inside the block; more than ten alliances would
// write past the block, and stop the setup before anything is changed.
[[nodiscard]] std::expected<void, SetupStop> build_weapon_table(SettingsBlock& settings, MatchState& match);

// The weapon's availability for a weapon kind 1..70, the only kinds the
// game asks about. These kinds first take a test of their own:
// - the Earthquake, the Nuclear Bomb and Armageddon are withheld while shots
//   keep the turn (SettingsBlock::shots_keep_turn) and
//   SettingsBlock::world_weapons_kept is clear;
// - the Donkey while the terrain is indestructible
//   (SettingsBlock::indestructible_terrain);
// - the Invisibility in playback while one participant or none plays, and
// live without the network's event sink;
// - the Double Time from logic 210 with a turn of 0x8000 seconds or more;
// then, for every kind, BLOCKED_BY_BORDER (or WITHHELD below logic 42 or
// without SettingsBlock::undefined_weapons_cleared), SUPER_WEAPONS_OFF
// (WITHHELD below logic 42), and the Super Sheep (with
// SettingsBlock::withholds_super_sheep) or the Aqua Sheep withheld by the
// participant rule.
[[nodiscard]] WeaponAvailability weapon_availability(const SettingsBlock& settings, const MatchState& match,
                                                     std::int32_t weapon);

}  // namespace wh::sim::setup
