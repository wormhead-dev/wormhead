// SPDX-License-Identifier: GPL-3.0-or-later
#include <random_platform.hh>

#include <wh/windows/random.hh>

#include <cstdint>
#include <span>

namespace wh::sdl {

bool fill_system_random_bytes(std::span<std::uint8_t> out) { return windows::fill_random_bytes(out); }

}  // namespace wh::sdl
