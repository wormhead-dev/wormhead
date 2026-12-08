// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/input/text_input.hh>

#include <wh/sdl/messages.hh>

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_video.h>

namespace wh::sdl {

std::expected<void, std::string> start_text_input(SDL_Window* window) {
    if (!SDL_StartTextInput(window)) {
        return std::unexpected(last_error());
    }

    return {};
}

std::expected<void, std::string> stop_text_input(SDL_Window* window) {
    if (!SDL_StopTextInput(window)) {
        return std::unexpected(last_error());
    }

    return {};
}

bool text_input_active(SDL_Window* window) { return SDL_TextInputActive(window); }

std::expected<void, std::string> set_text_input_caret(SDL_Window* window, const Caret& caret) {
    // SDL takes the area in window coordinates, which a high-density display
    // has fewer of than pixels.
    const float density = SDL_GetWindowPixelDensity(window);
    const float pixels_per_unit = density > 0.0F ? density : 1.0F;
    const SDL_Rect area = {.x = static_cast<int>(caret.x / pixels_per_unit),
                           .y = static_cast<int>(caret.y / pixels_per_unit),
                           .w = 1,
                           .h = static_cast<int>(caret.height / pixels_per_unit)};
    if (!SDL_SetTextInputArea(window, &area, 0)) {
        return std::unexpected(last_error());
    }

    return {};
}

}  // namespace wh::sdl
