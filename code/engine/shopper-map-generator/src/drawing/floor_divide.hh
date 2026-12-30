// SPDX-License-Identifier: GPL-3.0-or-later
// Division that rounds down for negative numbers too, so that a shape is the
// same wherever on the map it is drawn.
#pragma once

#include <cstdint>

namespace wh::shopper_map_generator {

// The divisor is positive.
[[nodiscard]] constexpr std::int64_t floor_divide(std::int64_t dividend, std::int64_t divisor) {
    const std::int64_t quotient = dividend / divisor;
    return dividend % divisor < 0 ? quotient - 1 : quotient;
}

}  // namespace wh::shopper_map_generator
