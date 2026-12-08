// SPDX-License-Identifier: GPL-3.0-or-later
// A game controller was connected or removed; a removed gamepad lets go of
// everything it held.
#pragma once

#include <cstdint>

namespace wh::controls {

struct GamepadEvent {
    std::uint8_t gamepad = 0;
    bool connected = false;

    friend bool operator==(const GamepadEvent&, const GamepadEvent&) = default;
};

}  // namespace wh::controls
