// SPDX-License-Identifier: GPL-3.0-or-later
// What a read of the pointing device gives: the motion since the last commit
// and the buttons it reports.
#pragma once

#include <wh/controls/devices/pointer_buttons.hh>
#include <wh/controls/events/pointer_motion.hh>

namespace wh::controls {

struct PointerReading {
    PointerMotion motion;
    // The buttons down and not consumed since a read last saw them up.
    PointerButtons buttons;

    friend bool operator==(const PointerReading&, const PointerReading&) = default;
};

}  // namespace wh::controls
