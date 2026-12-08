// SPDX-License-Identifier: GPL-3.0-or-later
// The wheel turned by whole notches; positive is away from the user, and
// right.
#pragma once

#include <cstdint>

namespace wh::controls {

struct WheelEvent {
    std::int32_t x = 0;
    std::int32_t y = 0;

    friend bool operator==(const WheelEvent&, const WheelEvent&) = default;
};

}  // namespace wh::controls
