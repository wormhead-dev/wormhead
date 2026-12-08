// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/input/text.hh>

#include <SDL3/SDL_stdinc.h>

#include <cstddef>

namespace wh::sdl {

std::u32string code_points(std::string_view text) {
    std::u32string points;
    const char* next = text.data();
    std::size_t left = text.size();
    // SDL_StepUTF8 stops without moving at the end and at a NUL, giving 0.
    while (const Uint32 point = SDL_StepUTF8(&next, &left)) {
        points.push_back(static_cast<char32_t>(point));
    }

    return points;
}

}  // namespace wh::sdl
