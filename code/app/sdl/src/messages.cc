// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/messages.hh>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_messagebox.h>

namespace wh::sdl {

std::string last_error() { return SDL_GetError(); }

void show_error(const char* title, const std::string& text) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, text.c_str(), nullptr);
}

}  // namespace wh::sdl
