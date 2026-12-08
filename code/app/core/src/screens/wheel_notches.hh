// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace wh::app {

// A mouse wheel's turns as whole notches: a wheel may turn by parts of one,
// which are carried until they add up to one.
class WheelNotches {
public:
    // The most notches carried either way, more than a zoom has: what a
    // device calls a turn may be any number.
    static constexpr float MOST_CARRIED = 64.0F;

    // The whole notches `turned` makes with the part carried from the turns
    // before, toward zero, so what is carried keeps the turn's way. A turn
    // that is no number is none, and leaves what was carried.
    [[nodiscard]] std::int32_t turn(float turned);

private:
    float carried_ = 0.0F;
};

}  // namespace wh::app
