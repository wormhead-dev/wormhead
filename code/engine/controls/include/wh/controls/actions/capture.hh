// SPDX-License-Identifier: GPL-3.0-or-later
// What a context takes from the contexts under it while it is live.
#pragma once

#include <cstdint>

namespace wh::controls {

enum class Capture : std::uint8_t {
    NONE,
    KEYBOARD,  // the keys: a text line takes the keyboard and leaves the mouse
    ALL,       // every control: a menu
    BOUND,     // the controls its own actions are bound to: a panel's keys
};

}  // namespace wh::controls
