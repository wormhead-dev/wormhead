// SPDX-License-Identifier: GPL-3.0-or-later
// The easing WA.exe's worms and panels use.
#pragma once

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstdint>

namespace wh::sim {

// Moves `value` toward `target` by a tenth of the distance, at least
// `min_step`, landing on it once within a step.
inline void ease_toward(std::int32_t min_step, std::int32_t& value, std::int32_t target) {
    const std::int32_t current = value;
    const std::int32_t gap = math::wrapping_sub(target, current);
    std::int32_t step = math::wrapping_abs(static_cast<std::int32_t>((static_cast<std::int64_t>(gap) * 6553) >> 16));
    step = std::max(step, min_step);

    if (math::wrapping_abs(gap) <= step) {
        value = target;
    } else {
        value = math::wrapping_add(current, target < current ? -step : step);
    }
}

}  // namespace wh::sim
