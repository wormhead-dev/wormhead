// SPDX-License-Identifier: GPL-3.0-or-later
// A mouse button.
#pragma once

#include <cstddef>
#include <cstdint>

namespace wh::controls {

enum class MouseButton : std::uint8_t {
    LEFT,
    RIGHT,
    MIDDLE,
    BACK,     // the first side button
    FORWARD,  // the second side button
};

inline constexpr std::size_t MOUSE_BUTTON_COUNT = 5;

}  // namespace wh::controls
