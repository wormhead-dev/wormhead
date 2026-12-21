// SPDX-License-Identifier: GPL-3.0-or-later
// Internal: the low-level WORMHEAD rule activation on a built match. The
// playable set_up_match path validates the request (including support) and
// only then calls this; synthetic tests and later phases can exercise the
// activation step directly without bypassing the playable gate.
#pragma once

#include <wh/sim/setup/built_match.hh>
#include <wh/sim/state/wormhead_rules.hh>

namespace wh::match_setup {

// Moves `built` to WORMHEAD's logic version and records `rules`, unless the
// rule state has no active rule.
void apply_wormhead_rules(sim::setup::BuiltMatch& built, const sim::WormheadRules& rules);

}  // namespace wh::match_setup
