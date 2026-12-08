// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace wh::rmlui {

// Where a page sits among the interface's pages, from the bottom up. Pages
// on MENU and DIALOG take all input while they're shown; pages on HUD and
// OVERLAY take only what they use, and leave the focus where it was.
// The game's world is no page layer: it's always drawn under every page.
enum class PageLayer : std::uint8_t {
    HUD,
    MENU,
    // Modal: while a dialog has the focus, no other page gets the mouse.
    DIALOG,
    OVERLAY,
};

}  // namespace wh::rmlui
