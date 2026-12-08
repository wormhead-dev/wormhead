// SPDX-License-Identifier: GPL-3.0-or-later
// The two divisions the wind field's force takes: a product divided by
// about 3 * 2^14 through a
// reciprocal of a third folded three times, as WA.exe's own routines do
// it. The folds stop short of an exact quotient, so the results are WA.exe's
// to the last bit, not the true quotient's. Both were checked against the
// originals inside WA.exe.
#pragma once

#include <cstdint>

namespace wh::math {

// A signed 96-bit product in three words, low first.
struct Product96 {
    std::uint32_t low = 0;
    std::uint32_t middle = 0;
    std::int32_t high = 0;
};

// The division of a 96-bit product: its quotient's low word.
[[nodiscard]] std::int32_t wind_divide(const Product96& product);

// The division of a 64-bit value.
[[nodiscard]] std::int32_t wind_divide(std::int64_t value);

// The 96-bit product of a 64-bit value and a 32-bit one as WA.exe forms
// it: the low word's unsigned product, the high word's signed one.
[[nodiscard]] Product96 wind_product(std::int64_t value, std::int32_t factor);

}  // namespace wh::math
