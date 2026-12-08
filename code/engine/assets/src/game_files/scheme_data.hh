// SPDX-License-Identifier: GPL-3.0-or-later
// The game's scheme data (scheme_data.cc), private to wh-assets.
#pragma once

#include <wh/assets/game_files/scheme.hh>

#include <cstdint>
#include <span>

namespace wh::assets::scheme_data {

// The extended options a v1 or v2 scheme gets.
[[nodiscard]] std::span<const std::uint8_t, SCHEME_EXTENDED_SIZE> extended_defaults();
// Per weapon 0-38, the first non-standard power.
[[nodiscard]] std::span<const std::uint8_t, 39> power_limits();

}  // namespace wh::assets::scheme_data
