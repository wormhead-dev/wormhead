// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <span>

namespace wh::sdl {

// 32 random bits from SDL's generator (SDL_rand_bits), which seeds itself
// from the clock the first time: different on every run, not for secrets.
[[nodiscard]] std::uint32_t random_bits();

// Fills `out` from the operating system's cryptographic random generator
// (BCryptGenRandom on Windows, arc4random_buf on Apple/BSD, getrandom on Linux;
// returns false where none is available).
[[nodiscard]] bool fill_random_bytes(std::span<std::uint8_t> out);

}  // namespace wh::sdl
