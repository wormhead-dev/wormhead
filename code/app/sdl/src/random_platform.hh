// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <span>

namespace wh::sdl {

[[nodiscard]] bool fill_system_random_bytes(std::span<std::uint8_t> out);

}  // namespace wh::sdl
