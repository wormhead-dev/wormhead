// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/screen_ids.hh>

#include <SDL3/SDL_video.h>

#include <string>

namespace wh::sdl {

// SDL gives nothing of a monitor here that stays from one run to the next:
// a screen is kept by its name alone.
std::string screen_id(SDL_DisplayID /*screen*/) { return {}; }

}  // namespace wh::sdl
