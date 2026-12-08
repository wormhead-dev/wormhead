// SPDX-License-Identifier: GPL-3.0-or-later
// The easing the landscape's wind and a worm's weapon icon share: a tenth of
// the gap (6553 / 65536), at least the minimum step, landing on the target once
// within a step of it.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstdint>

namespace wh::renderer::match_view {

[[nodiscard]] inline math::Fixed approach(math::Fixed value, math::Fixed target, std::int32_t minimum_step) {
    constexpr std::int32_t APPROACH_FRACTION = 6553;
    constexpr std::int32_t WHOLE_SHIFT = 16;
    const std::int32_t gap = math::wrapping_sub(target.raw(), value.raw());
    const auto tenth = static_cast<std::int32_t>((static_cast<std::int64_t>(gap) * APPROACH_FRACTION) >> WHOLE_SHIFT);
    const std::int32_t step = std::max(minimum_step, math::wrapping_abs(tenth));
    if (math::wrapping_abs(gap) <= step) {
        return target;
    }

    return math::Fixed::from_raw(math::wrapping_add(value.raw(), target < value ? -step : step));
}

}  // namespace wh::renderer::match_view
