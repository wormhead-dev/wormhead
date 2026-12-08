// SPDX-License-Identifier: GPL-3.0-or-later
// What a trigger needs of Shift, Ctrl or Alt.
#pragma once

#include <cstdint>

namespace wh::controls {

enum class Modifier : std::uint8_t {
    ANY,
    UP,
    DOWN,
};

}  // namespace wh::controls
