// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace wh::sdl {

// 32 random bits from SDL's generator (SDL_rand_bits), which seeds itself
// from the clock the first time: different on every run, not for secrets.
[[nodiscard]] std::uint32_t random_bits();

}  // namespace wh::sdl
