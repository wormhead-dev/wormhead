// SPDX-License-Identifier: GPL-3.0-or-later
// A lock key's light: Caps, Num or Scroll Lock is on or off, as the platform
// reports it.
#pragma once

#include <wh/controls/events/key.hh>

namespace wh::controls {

struct LockEvent {
    Key key = Key::NONE;
    bool on = false;

    friend bool operator==(const LockEvent&, const LockEvent&) = default;
};

}  // namespace wh::controls
