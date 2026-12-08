// SPDX-License-Identifier: GPL-3.0-or-later
// The rules that follow the participants' versions, kept in the match's data
// and read throughout the match: two steps of the game's,
// each in its own .cc (docs/design/setup.md, 4.7).
#pragma once

#include <wh/sim/state/match_setup.hh>
#include <wh/sim/state/settings_block.hh>

namespace wh::sim::setup {

// The compatibility flags
// the match's start sets from the participants' builds.
void apply_version_compat_flags(const SettingsBlock& settings, MatchSetup& setup);

// The participants' traits: the rules the setup's last pass
// takes from the oldest participant.
void classify_participants(const SettingsBlock& settings, MatchSetup& setup);

}  // namespace wh::sim::setup
