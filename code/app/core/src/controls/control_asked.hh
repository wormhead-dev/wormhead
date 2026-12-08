// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>

namespace wh::app {

// Which of a Controls row's two columns: the keys or the gamepad's.
enum class ControlDevice : std::uint8_t {
    KEYBOARD,
    GAMEPAD,
};

// A Controls row asked for a new key or button: the next one pressed on
// `device` binds it.
struct ControlAsked {
    std::size_t row = 0;
    ControlDevice device = ControlDevice::KEYBOARD;

    friend bool operator==(const ControlAsked&, const ControlAsked&) = default;
};

}  // namespace wh::app
