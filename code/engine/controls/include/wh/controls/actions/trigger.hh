// SPDX-License-Identifier: GPL-3.0-or-later
// One way to fire an action: a control, and what Shift, Ctrl and Alt must be
// when it is tested. A trigger whose modifiers are wrong tests nothing, so in
// WA.exe's edge model it takes no press either (the game reads the three before
// it tests the key).
#pragma once

#include <wh/controls/actions/modifier.hh>
#include <wh/controls/events/control.hh>

namespace wh::controls {

struct Trigger {
    Control control;
    Modifier shift = Modifier::ANY;
    Modifier ctrl = Modifier::ANY;
    Modifier alt = Modifier::ANY;

    friend bool operator==(const Trigger&, const Trigger&) = default;
};

}  // namespace wh::controls
