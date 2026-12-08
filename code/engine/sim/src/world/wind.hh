// SPDX-License-Identifier: GPL-3.0-or-later
// The wind the background objects show: each eases its own copy toward the
// current target by 327 (0.005) a frame, the way the landscape entity and
// the decor both do it.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

namespace wh::sim {

inline constexpr std::int32_t WIND_EASE_STEP = 327;

// The next frame's wind: the target once it is less than a step away
// (compared as a wrapping magnitude), else one step toward it.
[[nodiscard]] inline math::Fixed ease_wind(math::Fixed wind, math::Fixed target) {
    if (math::wrapping_abs((target - wind).raw()) < WIND_EASE_STEP) {
        return target;
    }

    const math::Fixed step = math::Fixed::from_raw(WIND_EASE_STEP);
    return wind < target ? wind + step : wind - step;
}

}  // namespace wh::sim
