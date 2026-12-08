// SPDX-License-Identifier: GPL-3.0-or-later
// The cursor of a weapon aimed at a point: where it is, in 16.16, and where it
// was when its position was last sent (command 17). This machine's alone; the
// match learns it from the commands.
#pragma once

#include <cstdint>

namespace wh::controls {

struct Cursor {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t sent_x = 0;
    std::int32_t sent_y = 0;

    friend bool operator==(const Cursor&, const Cursor&) = default;
};

}  // namespace wh::controls
