// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::ScreenFade -- the three fractions the palette's
// fade reads (through wh::renderer::apply_fade):
// - the water's and the screen's flash, which
//   the manager's step writes from the sky's flash: the water's
//   is the flash's strength, the screen's 1 less three times its progress,
//   and the screen's goes back to 0 when the flash ends;
// - the fade to black, from 1 at the match's start, ramped by 3932
//   each display tick toward 0, or toward 1 while the engine fades
//   out.
// wh-sim keeps the flash's progress and target, not these fractions, which
// only the display reads.
#pragma once

#include <wh/renderer/palette/palette.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::renderer::match_view {

class ScreenFade {
public:
    // After each step: the flash's fractions as the step wrote them. A step
    // without a flash leaves them as they were.
    void after_step(const sim::MatchState& match);

    // Each display tick: the fade to black moves 3932 toward 1 when
    // `to_black`, else toward 0.
    void tick(bool to_black);

    [[nodiscard]] const renderer::FadeState& state() const { return state_; }

private:
    // No flash, all black.
    renderer::FadeState state_{.to_black = 0x10000, .water_flash = 0, .screen_flash = 0};
};

}  // namespace wh::renderer::match_view
