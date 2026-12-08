// SPDX-License-Identifier: GPL-3.0-or-later
// A game controller's button, by position (the layout SDL's gamepads use):
// SOUTH is the bottom face button whatever its label.
#pragma once

#include <cstddef>
#include <cstdint>

namespace wh::controls {

enum class GamepadButton : std::uint8_t {
    SOUTH,
    EAST,
    WEST,
    NORTH,
    BACK,
    GUIDE,
    START,
    LEFT_STICK,
    RIGHT_STICK,
    LEFT_SHOULDER,
    RIGHT_SHOULDER,
    DPAD_UP,
    DPAD_DOWN,
    DPAD_LEFT,
    DPAD_RIGHT,
};

inline constexpr std::size_t GAMEPAD_BUTTON_COUNT = 15;

}  // namespace wh::controls
