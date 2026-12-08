// SPDX-License-Identifier: GPL-3.0-or-later
// A key went down (again while held: the platform's auto-repeat) or up.
#pragma once

#include <wh/controls/events/key.hh>

namespace wh::controls {

struct KeyEvent {
    Key key = Key::NONE;
    bool down = false;

    friend bool operator==(const KeyEvent&, const KeyEvent&) = default;
};

}  // namespace wh::controls
