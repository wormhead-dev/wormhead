// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL3/SDL_video.h>

#include <expected>
#include <string>

namespace wh::sdl {

// Where a text field's caret is, in the window's pixels: its top and the
// line's height.
struct Caret {
    float x = 0.0F;
    float y = 0.0F;
    float height = 0.0F;
};

// These take SDL's window rather than its owner, since the interface keeps it
// while the app moves the owner.

// The window gets TextTyped events from then on. An input method may show its
// own window for them, and a phone its keyboard.
[[nodiscard]] std::expected<void, std::string> start_text_input(SDL_Window* window);
[[nodiscard]] std::expected<void, std::string> stop_text_input(SDL_Window* window);
[[nodiscard]] bool text_input_active(SDL_Window* window);
// An input method puts its window under the caret.
[[nodiscard]] std::expected<void, std::string> set_text_input_caret(SDL_Window* window, const Caret& caret);

}  // namespace wh::sdl
