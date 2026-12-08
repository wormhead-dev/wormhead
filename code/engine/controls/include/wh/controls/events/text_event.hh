// SPDX-License-Identifier: GPL-3.0-or-later
// A character typed, as a Unicode code point.
#pragma once

namespace wh::controls {

struct TextEvent {
    char32_t code_point = 0;

    friend bool operator==(const TextEvent&, const TextEvent&) = default;
};

}  // namespace wh::controls
