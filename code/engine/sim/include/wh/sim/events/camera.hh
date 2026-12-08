// SPDX-License-Identifier: GPL-3.0-or-later
// What the match tells a frontend's camera beyond its focus boxes
// (state/camera_focus.hh): the reason it should look at least as eagerly as,
// and how long it should hold still.
#pragma once

#include <cstdint>

namespace wh::sim {

// It (and for a worm still to be placed, with 14): every reason's box
// is cleared and the set box too; the camera looks next at reasons up
// to `level`.
struct CameraFocusReset {
    std::int32_t level = 0;
    friend bool operator==(const CameraFocusReset&, const CameraFocusReset&) = default;
};

// The manager's camera hold: 0 at messages SELECT_WEAPON, SWITCH_WORM and NEXT_WORM (a weapon chosen,
// another worm), minus message CAMERA's word. Message PRESENTATION and CAMERA_POINTER, a frontend's,
// move it on.
struct CameraHold {
    std::int32_t frames = 0;
    friend bool operator==(const CameraHold&, const CameraHold&) = default;
};

}  // namespace wh::sim
