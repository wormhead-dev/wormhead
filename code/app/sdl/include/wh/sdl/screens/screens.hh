// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/screens/saved_screen.hh>
#include <wh/sdl/window/window.hh>

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace wh::sdl {

// The screens connected now, in the order the system lists them, each by a
// name of its own: its own, but for a second screen of the same name, " (2)"
// after it, and so on. None when SDL can't list them.
[[nodiscard]] std::vector<std::string> screen_names();
// The screen the window is on, as the app keeps it; empty when SDL can't
// tell.
[[nodiscard]] SavedScreen window_screen(const Window& window);
// The window moves to the middle of the screen `name` names, as screen_names
// gives it, made smaller where it doesn't fit with its title bar; a
// maximized window is maximized there, and a fullscreen one fills it: that
// screen, as the app keeps it. A name no screen has now leaves it where it
// is, and says so.
[[nodiscard]] std::expected<SavedScreen, std::string> move_to_screen(const Window& window, std::string_view name);

}  // namespace wh::sdl
