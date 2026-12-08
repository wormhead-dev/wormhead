// SPDX-License-Identifier: GPL-3.0-or-later
// The shuffle bags the setup's last pass stocks: the crate kinds, the weapons a
// crate may hold, and three small draws.
#pragma once

#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>

#include <cstdint>

namespace wh::sim::setup {

// Block N of the setup's last pass: bag 0 (five 0s and a 1), the
// crate chances cut to 100 in total in the settings block itself (WA.exe
// edits the scheme in place), bag 6 one token per percent of each crate
// kind (1 weapon, 2 utility, 4 health, 0 the fourth), bag 2 (0, 1) and bag
// 8 (0..3).
void fill_starting_bags(SettingsBlock& settings, RandomBlock& random);

// Bag 4: every weapon kind from 1 to 70 the match makes available
// (setup/weapon_table.hh); below logic 77 a negative answer counts as
// available too.
void fill_weapon_bag(const SettingsBlock& settings, MatchState& match);

}  // namespace wh::sim::setup
