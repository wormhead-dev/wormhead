// SPDX-License-Identifier: GPL-3.0-or-later
// A game controller's axis: the sticks run from -32768 (left, up) to 32767
// (right, down); the triggers from 0 to 32767.
#pragma once

#include <cstddef>
#include <cstdint>

namespace wh::controls {

enum class GamepadAxis : std::uint8_t {
    LEFT_X,
    LEFT_Y,
    RIGHT_X,
    RIGHT_Y,
    LEFT_TRIGGER,
    RIGHT_TRIGGER,
};

inline constexpr std::size_t GAMEPAD_AXIS_COUNT = 6;

}  // namespace wh::controls
