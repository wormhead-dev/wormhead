// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::ScreenShake -- how far the frame shakes across and
// the offset that puts on the camera the frame's queue is drawn through. The
// match writes it, but only the display reads it, so wh-sim leaves it out and
// the view keeps it from the step's events and the manager's state:
// - each explosion (message EXPLOSION) adds 8.0 while projectiles rain, up to 32.0;
// - the manager's message FRAME moves it a tenth of the way back to 0, at least
//   1966 raw;
// - an earthquake and then the sky's flash set it to
//   8 times their strength while they last, and to 0 on the step their
//   strength comes down to 0 exactly.
// Its partner down the screen is only ever 0, so the
// frame shakes across alone.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::renderer::match_view {

class ScreenShake {
public:
    // The step's events, in order.
    void on_event(const sim::MatchEvent& event);

    // After each step: the step's explosions, then the manager's message FRAME.
    void after_step(const sim::MatchState& match);

    [[nodiscard]] std::int32_t amount() const { return amount_; }  // 16.16

    // The frame's offset across: the amount times the cosine of 7 * (drawn_part
    // + (frames_shown << 16)) / 50, a turn being 0x10000 (the sine table read a
    // quarter turn on); `drawn_part` is the display's place between steps,
    // `frames_shown` the frames shown so far.
    [[nodiscard]] math::Fixed offset(std::int32_t drawn_part, std::int32_t frames_shown) const;

private:
    std::int32_t amount_ = 0;  // 0 when the match is set up
    std::int32_t explosions_ = 0;
    // The manager's earthquake and flash strengths and its rain of
    // projectiles as the last step left them.
    std::int32_t quake_ = 0;
    std::int32_t flash_ = 0;
    std::int32_t rain_left_ = 0;
};

}  // namespace wh::renderer::match_view
