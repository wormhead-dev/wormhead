// SPDX-License-Identifier: GPL-3.0-or-later
// One of the pointing device's three buttons, by WA.exe's bit for it.
#pragma once

#include <cstddef>
#include <cstdint>

namespace wh::controls {

enum class PointerButton : std::uint8_t {
    PRIMARY = 1,    // the left button: picks, places, aims
    SECONDARY = 2,  // the right button: the weapon panel
    TERTIARY = 4,   // the middle button: the cursor moves four times as far
};

inline constexpr std::size_t POINTER_BUTTON_COUNT = 3;

}  // namespace wh::controls
