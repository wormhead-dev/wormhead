// SPDX-License-Identifier: GPL-3.0-or-later
// What one event did besides the controls' state: a request for the window, and
// whether it ends the match, which stops the match's frames: Alt+F4, or any
// input while the match ends on any input.
#pragma once

#include <wh/controls/devices/window_request.hh>

namespace wh::controls {

struct EventOutcome {
    WindowRequest request = WindowRequest::NONE;
    bool ends_match = false;

    friend bool operator==(const EventOutcome&, const EventOutcome&) = default;
};

}  // namespace wh::controls
