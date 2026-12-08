// SPDX-License-Identifier: GPL-3.0-or-later
// A control's latch: a press some query has taken (a byte per key, in WA.exe).
// The value says which kind of query took it, which decides what gives the
// press back.
#pragma once

#include <cstdint>

namespace wh::controls {

enum class Latch : std::uint8_t {
    NONE = 0,
    // Taken by a query that repeats: the control's next auto-repeat frees it.
    REPEATING = 1,
    // Taken once: only a release frees it.
    ONCE = 2,
};

}  // namespace wh::controls
