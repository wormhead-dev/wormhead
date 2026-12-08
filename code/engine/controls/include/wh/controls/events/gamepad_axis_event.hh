// SPDX-License-Identifier: GPL-3.0-or-later
// A game controller's axis moved (gamepad_axis.hh gives the ranges).
#pragma once

#include <wh/controls/events/gamepad_axis.hh>

#include <cstdint>

namespace wh::controls {

struct GamepadAxisEvent {
    std::uint8_t gamepad = 0;
    GamepadAxis axis = GamepadAxis::LEFT_X;
    std::int16_t value = 0;

    friend bool operator==(const GamepadAxisEvent&, const GamepadAxisEvent&) = default;
};

}  // namespace wh::controls
