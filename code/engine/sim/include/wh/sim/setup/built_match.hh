// SPDX-License-Identifier: GPL-3.0-or-later
// A match the construction has built: its state, and the settings block,
// which the setup's last pass edits on the way (the four crate
// chances), so the edited block is part of the result. No equality:
// MatchState has none (its object tree is compared through the stream).
#pragma once

#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>

namespace wh::sim::setup {

struct BuiltMatch {
    MatchState state;
    SettingsBlock settings{};
};

}  // namespace wh::sim::setup
