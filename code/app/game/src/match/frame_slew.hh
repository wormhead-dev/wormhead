// SPDX-License-Identifier: GPL-3.0-or-later
// What WA.exe works out once for each displayed frame of a match from the time
// the frame took, for everything on the match's screen that slides or eases:
// the HUD's slides, the Escape menu's and its confirmation's, and the camera.
#pragma once

#include <wh/renderer/match_view/hud/phone.hh>

#include <cstdint>

namespace wh::game {

struct FrameSlew {
    // The HUD's and the Escape menu's least step: the frame's seconds times
    // 3.75, 16.16, a 50th of a second's at most.
    std::int32_t speed = 0;
    // The frame's length in engine frames, 16.16; the slides' least step, the
    // seconds times 7.5, a 50th of a second's at most; the share of the
    // distance a slide closes, 1 - e to -5.268 times the seconds; and the
    // camera's weight, e to -11.157 times the seconds.
    renderer::match_view::EngineSlew slew{};
};

// The frame's slew, `passed_ms` after the frame before.
[[nodiscard]] FrameSlew frame_slew(std::uint64_t passed_ms);

}  // namespace wh::game
