// SPDX-License-Identifier: GPL-3.0-or-later
#include <window/window_place.hh>

#include <wh/sdl/messages.hh>

#include <algorithm>

namespace wh::sdl {

WindowPlace centred_place(const SDL_Rect& room, const WindowBorders& borders, int width, int height) {
    const int most_width = std::max(room.w - borders.left - borders.right, 1);
    const int most_height = std::max(room.h - borders.top - borders.bottom, 1);
    const int fitted_width = std::min(width, most_width);
    const int fitted_height = std::min(height, most_height);
    return {.x = room.x + borders.left + ((most_width - fitted_width) / 2),
            .y = room.y + borders.top + ((most_height - fitted_height) / 2),
            .width = fitted_width,
            .height = fitted_height};
}

std::expected<void, std::string> place_on_screen(SDL_Window* window, SDL_DisplayID screen) {
    SDL_Rect room{};
    int width = 0;
    int height = 0;
    if (!SDL_GetDisplayUsableBounds(screen, &room) || !SDL_GetWindowSize(window, &width, &height)) {
        return std::unexpected(last_error());
    }

    // Where SDL can't tell the borders, as some window systems before a
    // window first shows, the room is the inside's.
    WindowBorders borders;
    if (!SDL_GetWindowBordersSize(window, &borders.top, &borders.left, &borders.bottom, &borders.right)) {
        borders = {};
    }

    const WindowPlace place = centred_place(room, borders, width, height);
    const bool resized = place.width != width || place.height != height;
    if ((resized && !SDL_SetWindowSize(window, place.width, place.height)) ||
        !SDL_SetWindowPosition(window, place.x, place.y)) {
        return std::unexpected(last_error());
    }

    // A window system that moves windows later, as X11's, has moved it
    // before what comes next; a time out leaves it to finish on its own.
    SDL_SyncWindow(window);
    return {};
}

}  // namespace wh::sdl
