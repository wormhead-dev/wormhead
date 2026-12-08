// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL3/SDL_video.h>

#include <string>

namespace wh::sdl {

// The id the system gives the monitor `screen` shows on (SavedScreen::id):
// Windows' device path for it; empty on other systems, and where Windows
// doesn't say.
[[nodiscard]] std::string screen_id(SDL_DisplayID screen);

}  // namespace wh::sdl
