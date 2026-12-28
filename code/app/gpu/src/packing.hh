// SPDX-License-Identifier: GPL-3.0-or-later
// Small sums the packers of the shaders' uniforms and buffers share.
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <cstdint>

namespace wh::gpu {

// A whole colour, or a whole share of one, in 256ths.
inline constexpr std::uint32_t WHOLE_COLOUR = 256;

// A colour as the shaders read one: red in the low byte, then green and blue.
[[nodiscard]] constexpr std::uint32_t packed_rgb(const assets::Rgb& colour) {
    constexpr std::uint32_t GREEN_SHIFT = 8;
    constexpr std::uint32_t BLUE_SHIFT = 16;
    return std::uint32_t{colour.red} | (std::uint32_t{colour.green} << GREEN_SHIFT) |
           (std::uint32_t{colour.blue} << BLUE_SHIFT);
}

// A division by a positive `divisor` that rounds toward negative infinity.
[[nodiscard]] constexpr std::int64_t floor_div(std::int64_t dividend, std::int64_t divisor) {
    return dividend >= 0 ? dividend / divisor : -((-dividend + divisor - 1) / divisor);
}

}  // namespace wh::gpu
