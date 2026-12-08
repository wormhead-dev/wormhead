// SPDX-License-Identifier: GPL-3.0-or-later
// A game controller's button went down or up.
#pragma once

#include <wh/controls/events/gamepad_button.hh>

#include <cstdint>

namespace wh::controls {

struct GamepadButtonEvent {
    std::uint8_t gamepad = 0;
    GamepadButton button = GamepadButton::SOUTH;
    bool down = false;

    friend bool operator==(const GamepadButtonEvent&, const GamepadButtonEvent&) = default;
};

}  // namespace wh::controls
