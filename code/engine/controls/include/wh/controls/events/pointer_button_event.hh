// SPDX-License-Identifier: GPL-3.0-or-later
// A mouse button went down or up.
#pragma once

#include <wh/controls/events/mouse_button.hh>

namespace wh::controls {

struct PointerButtonEvent {
    MouseButton button = MouseButton::LEFT;
    bool down = false;

    friend bool operator==(const PointerButtonEvent&, const PointerButtonEvent&) = default;
};

}  // namespace wh::controls
