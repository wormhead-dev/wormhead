// SPDX-License-Identifier: GPL-3.0-or-later
// What an event asks of the window rather than of the match, as the game's
// window acts on it before its key tables; the app carries it out.
#pragma once

#include <cstdint>

namespace wh::controls {

enum class WindowRequest : std::uint8_t {
    NONE,
    SCREENSHOT,      // Pause: the screen to User\Capture\screenNNNN.png
    MAP_CAPTURE,     // Alt+Pause: the map as a picture
    PALETTE_RESET,   // Shift+Pause: the palette sent to the display again, and a beep
    CURSOR_GRAB,     // Ctrl+G, where the match lets the cursor go
    CAPTURE_CURSOR,  // a click while the match does not own the cursor
};

}  // namespace wh::controls
