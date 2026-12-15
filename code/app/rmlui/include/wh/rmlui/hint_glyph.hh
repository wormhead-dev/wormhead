// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A key or gamepad button cap shown inside a <hint-glyph> element.

#include <string>

namespace wh::rmlui {

// What a <hint-glyph key="..."> element expands to: `both` when the same cap
// shows on keyboard and gamepad, or `pad` (.pad-only, optionally .round) and
// `key` (.key-only).
struct HintGlyph {
    std::string pad;
    std::string key;
    std::string both;
    bool round = false;
};

}  // namespace wh::rmlui
