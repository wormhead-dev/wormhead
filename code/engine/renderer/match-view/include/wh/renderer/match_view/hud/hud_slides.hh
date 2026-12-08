// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's HUD slides that the match does not keep: how far
// the team panel has slid in by the player's key, how far it is kept out while
// a flying projectile is below the water, and how far the replay clock has slid
// in. Each is 16.16, 0 out of sight and 1.0 in place. The first and the last
// move once a frame (message DISPLAY_FRAME), the second once a step (message FRAME).
#pragma once

#include <cstdint>

namespace wh::renderer::match_view {

struct HudSlides {
    std::int32_t panel = 0;
    bool panel_wanted = false;         // the panel key toggles it; the frontend's option at the start
    std::int32_t panel_out = 0x10000;  // 1.0 unless the panel is kept out
    std::int32_t replay = 0;
};

// The start of a match: the panel out of sight until it slides in, wanted as
// the frontend's option says.
[[nodiscard]] HudSlides start_hud_slides(bool panel_wanted);

// After a step: toward 0 while `kept_out` (the step's flying projectile was
// below the water), else toward 1.0, by 0xCCC.
void step_hud_slides(HudSlides& slides, bool kept_out);

// A frame (message DISPLAY_FRAME), at `speed` (its payload, 16.16): the
// panel moves by two-thirds of it toward where it is wanted, then the key
// (`panel_key`, the key that shows or hides the energy bars, while the
// display is on) toggles where it is wanted; the replay clock jumps in while
// the match replays and slides out by the same step, at once when within
// 0x1999.
void slide_hud(HudSlides& slides, std::int32_t speed, bool panel_key, bool replaying);

}  // namespace wh::renderer::match_view
