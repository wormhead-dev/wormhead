// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/window/window.hh>

#include <SDL3/SDL_video.h>

#include <expected>
#include <string>

namespace wh::sdl {

// What pixel_size says, for whichever owner holds the window.
[[nodiscard]] std::expected<PixelSize, std::string> window_pixel_size(SDL_Window* window);

}  // namespace wh::sdl
