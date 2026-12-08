// SPDX-License-Identifier: GPL-3.0-or-later What the recording's reader stores
// in the pre-match globals by itself, before the first setup function runs: the
// block cleared up to SettingsBlock::local_player and the fields it fills from
// the file's prefix and map descriptor, the active scheme and the rolling seed.
// The header's player and team slots stay in the request, which the setup
// functions read.
#pragma once

#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>

namespace wh::sim::setup {

// The pre-match globals as the match's teams and scheme setup finds them. Above
// SettingsBlock::local_player the block holds only the worker's own fields; the
// rest there is the process's options and paths, which no hashed byte reads.
[[nodiscard]] PreMatch begin_pre_match(const MatchRequest& request);

}  // namespace wh::sim::setup
