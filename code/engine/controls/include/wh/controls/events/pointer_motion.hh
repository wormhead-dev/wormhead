// SPDX-License-Identifier: GPL-3.0-or-later
// The pointer moved by whole pixels.
#pragma once

#include <cstdint>

namespace wh::controls {

struct PointerMotion {
    std::int32_t dx = 0;
    std::int32_t dy = 0;

    friend bool operator==(const PointerMotion&, const PointerMotion&) = default;
};

}  // namespace wh::controls
