// SPDX-License-Identifier: GPL-3.0-or-later
// Which part of the game an action belongs to. A context is live or not, and
// may take the keyboard or every control from the contexts under it
// (context_stack.hh).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace wh::controls {

enum class Context : std::uint8_t {
    GAME,    // always: the chat line's opening, targets and closing, and the actions not known yet
    MATCH,   // the turn's worm: moving, jumping, firing, the weapon keys
    CURSOR,  // aiming a weapon with the cursor
    PANEL,   // the weapon panel
    CAMERA,
    HUD,     // what the screen shows
    REPLAY,  // the instant replay and a recording's playback
    CHAT,    // the chat line and its scroll-back
    MENU,    // the pause menu and the window
    POINTER, // controls standing in for the pointer's buttons
};

inline constexpr std::size_t CONTEXT_COUNT = 10;

// The context's name in a bindings file: its enumerator in lower case.
[[nodiscard]] std::string_view context_name(Context context);
// The context of a name, or nothing.
[[nodiscard]] std::optional<Context> context_named(std::string_view name);

}  // namespace wh::controls
