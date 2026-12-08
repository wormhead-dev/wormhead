// SPDX-License-Identifier: GPL-3.0-or-later
// A worm's idle animations: the one it stands in, the fidgets it plays now
// and then, and the idle version of whatever it stopped in.
#pragma once

#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <optional>

namespace wh::sim {

// The worm's own idle animation, and the alternate it may stand in (0 for
// none).
struct IdleAnimations {
    std::int32_t main;
    std::int32_t alternate;
};

[[nodiscard]] IdleAnimations idle_animations(const Worm& worm, MatchState& match);

// A worm idle without its turn now and then plays a fidget, drawn by
// weight. When the fidget is the cough, the draw that picks its sound.
std::optional<std::uint32_t> pick_idle_animation(Worm& worm, MatchState& match);

// An idle worm's animation goes back to its idle one.
void keep_idle_animation(Worm& worm, MatchState& match);

// The game's tail: the animation a worm stops in is replaced by its idle
// version (the table).
void play_idle_version(Worm& worm, std::int32_t previous_glyph, MatchState& match);

}  // namespace wh::sim
