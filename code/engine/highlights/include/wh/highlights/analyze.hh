// SPDX-License-Identifier: GPL-3.0-or-later
// wh::highlights::analyze -- a replay's best moments: its commands played
// back by the engine (wh::match_engine::play_back) with a Recorder watching,
// then find_moments on what it saw. The moments count only up to where the
// playback stopped: a replay that parts from WA.exe's match (a divergence)
// or reaches work the engine does not do yet stops early, and its result
// says so.
#pragma once

#include <wh/highlights/facts.hh>
#include <wh/highlights/moment.hh>
#include <wh/match_engine/playback.hh>
#include <wh/protocol/wagame.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <span>

namespace wh::highlights {

struct Analysis {
    match_engine::PlaybackResult playback;
    Facts facts;
    Moments moments;
};

// Plays `recorded` on `state` (the match as set up) as play_back does, with
// `options` (its observer and after_step are the analysis's own, any given
// are still told). `state` is the match as the playback left it.
[[nodiscard]] Analysis analyze(sim::MatchState& state, std::span<const protocol::wagame::RecordedCommand> recorded,
                               std::uint32_t start_checksum, const match_engine::PlaybackOptions& options = {});

}  // namespace wh::highlights
