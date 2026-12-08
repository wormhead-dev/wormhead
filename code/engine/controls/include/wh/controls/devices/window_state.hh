// SPDX-License-Identifier: GPL-3.0-or-later
// The window's state the window procedure checks before it takes an event.
#pragma once

namespace wh::controls {

struct WindowState {
    // The match owns the cursor. Without it keys, characters and motion go to
    // the system, and a click takes the cursor back.
    bool captured = true;
    // Any key, button or character ends the match instead.
    bool ends_on_input = false;
    // Ctrl+G grabs or releases the cursor.
    bool cursor_grab_allowed = false;
    // The window's own keys (Pause, Ctrl+G, Alt+F4) act before the match sees
    // them, as WA.exe's do; an app that handles them itself turns this off.
    bool shortcuts = true;

    friend bool operator==(const WindowState&, const WindowState&) = default;
};

}  // namespace wh::controls
