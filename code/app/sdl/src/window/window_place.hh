// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_video.h>

#include <expected>
#include <string>

namespace wh::sdl {

// The frame around a window's inside, as SDL_GetWindowBordersSize gives it:
// on Windows the title bar is the top.
struct WindowBorders {
    int top = 0;
    int left = 0;
    int bottom = 0;
    int right = 0;
};

// Where a window's inside goes, and its size, in the system's coordinates,
// which a screen to the left of or above the first has below 0.
struct WindowPlace {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool operator==(const WindowPlace&) const = default;
};

// A window `width` by `height` inside `borders` in the middle of a screen's
// `room` (SDL_GetDisplayUsableBounds: the screen less the taskbar), border
// and all; a window too big for the room is made as big as fits, so its
// title bar is on the screen.
[[nodiscard]] WindowPlace centred_place(const SDL_Rect& room, const WindowBorders& borders, int width, int height);

// The window, not maximized or fullscreen, put as centred_place says on
// `screen`, once the window system has done it.
[[nodiscard]] std::expected<void, std::string> place_on_screen(SDL_Window* window, SDL_DisplayID screen);

}  // namespace wh::sdl
