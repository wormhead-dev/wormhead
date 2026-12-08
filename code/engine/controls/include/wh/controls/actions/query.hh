// SPDX-License-Identifier: GPL-3.0-or-later
// What a query asks of an action: the four ways WA.exe asks about a control
// (HELD, PRESSED, PRESSED_ONCE and TAKEN), whose number is the latch a press
// gets.
#pragma once

#include <cstdint>

namespace wh::controls {

enum class Query : std::int8_t {
    // Down and its press not taken.
    HELD = 0,
    // A press not taken yet, which this query takes; the control's next
    // auto-repeat gives it back.
    PRESSED = 1,
    // The same, given back only by a release.
    PRESSED_ONCE = 2,
    // Its press was taken and the control is still down; takes nothing.
    TAKEN = -1,
};

}  // namespace wh::controls
