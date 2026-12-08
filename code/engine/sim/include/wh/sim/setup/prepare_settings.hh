// SPDX-License-Identifier: GPL-3.0-or-later
// The pre-match in the recording's reader's order, up to the land: the
// worker's stores, the match's teams and scheme setup, the scheme's expansion,
// the alliances, the weapon rows and the seed roll.
#pragma once

#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/setup/setup_stop.hh>

#include <expected>

namespace wh::sim::setup {

[[nodiscard]] std::expected<PreMatch, SetupStop> prepare_settings(const MatchRequest& request);

}  // namespace wh::sim::setup
