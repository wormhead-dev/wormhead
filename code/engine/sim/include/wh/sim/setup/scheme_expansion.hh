// SPDX-License-Identifier: GPL-3.0-or-later
// The active scheme into the settings block's
// match rules, ending with the version overrides as WA.exe does.
#pragma once

#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/setup/setup_stop.hh>

#include <expected>

namespace wh::sim::setup {

// Writes the weapons' parameters and the match rules up to
// SettingsBlock::early_emulation, from the scheme scaled by the strength
// tables of the match's logic version, and the compatibility family the
// playback's emulation switch picks (SettingsBlock::emulation_bucket to
// early_emulation). With scheme byte 0x22 (team weapons) it first rewrites
// the scheme's bytes 0xA0..0xBF. The game also seeds a random number from
// the clock here; nothing draws from it, so it is not reproduced. Stops where
// a weapon strength indexes past the strength tables where the game reads
// other data (see Strengths in scheme_expansion.cc).
[[nodiscard]] std::expected<void, SetupStop> expand_scheme(const MatchRequest& request, PreMatch& match);

// The extended options and the logic version's mode into the rules from
// SettingsBlock::teams_stock_alliance, and the compatibility family's overrides
// from the scheme's RubberWorm bytes.
void apply_compat_overrides(PreMatch& match);

}  // namespace wh::sim::setup
