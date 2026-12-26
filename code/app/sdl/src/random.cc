// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/random.hh>

#include <random_platform.hh>

#include <SDL3/SDL_stdinc.h>

#include <cstdint>
#include <span>

namespace wh::sdl {

std::uint32_t random_bits() { return SDL_rand_bits(); }

bool fill_random_bytes(std::span<std::uint8_t> out) { return fill_system_random_bytes(out); }

}  // namespace wh::sdl
