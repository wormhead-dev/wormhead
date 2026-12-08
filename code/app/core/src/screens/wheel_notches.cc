// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/wheel_notches.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace wh::app {

std::int32_t WheelNotches::turn(float turned) {
    if (!std::isfinite(turned)) {
        return 0;
    }

    carried_ = std::clamp(carried_ + turned, -MOST_CARRIED, MOST_CARRIED);
    const float notches = std::trunc(carried_);
    carried_ -= notches;
    return static_cast<std::int32_t>(notches);
}

}  // namespace wh::app
