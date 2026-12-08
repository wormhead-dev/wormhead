// SPDX-License-Identifier: GPL-3.0-or-later
// Shift, Ctrl and Alt, held or not as a key is pressed for a Controls row.
#pragma once

namespace wh::app {

struct HeldModifiers {
    bool shift = false;
    bool ctrl = false;
    bool alt = false;

    friend bool operator==(const HeldModifiers&, const HeldModifiers&) = default;
};

}  // namespace wh::app
