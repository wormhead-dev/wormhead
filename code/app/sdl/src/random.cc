// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/random.hh>

#include <SDL3/SDL_stdinc.h>

#include <cstdint>

namespace wh::sdl {

std::uint32_t random_bits() { return SDL_rand_bits(); }

}  // namespace wh::sdl
