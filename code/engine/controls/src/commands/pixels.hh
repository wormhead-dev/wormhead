// SPDX-License-Identifier: GPL-3.0-or-later
// Whole pixels and 16.16 positions, moved in whole numbers as the game
// moves them.
#pragma once

#include <wh/math/wrapping.hh>

#include <bit>
#include <cstdint>
#include <limits>

namespace wh::controls {

// Whole pixels to 16.16, wrapping as WA.exe's shift does.
[[nodiscard]] constexpr std::int32_t to_fixed(std::int32_t pixels) {
    return std::bit_cast<std::int32_t>(std::bit_cast<std::uint32_t>(pixels) << 16U);
}

// A position moved by a delta, held at the ends of 32 bits instead of wrapping.
[[nodiscard]] constexpr std::int32_t saturated(std::int32_t position, std::int32_t delta) {
    const std::int32_t sum = math::wrapping_add(position, delta);
    if (position < 0 && delta < 0 && sum > 0) {
        return std::numeric_limits<std::int32_t>::min();
    }

    if (position > 0 && delta > 0 && sum < 0) {
        return std::numeric_limits<std::int32_t>::max();
    }

    return sum;
}

}  // namespace wh::controls
