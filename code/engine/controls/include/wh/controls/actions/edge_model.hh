// SPDX-License-Identifier: GPL-3.0-or-later
// How a press is seen by the actions that share a control.
#pragma once

#include <cstdint>

namespace wh::controls {

enum class EdgeModel : std::uint8_t {
    // Each action keeps its own edges: a press one action took is still a
    // press for another on the same control, and a held control stays held.
    PER_ACTION,
    // WA.exe's: one latch per control, the devices' slots. A press one action
    // took is taken for every action on that control, a latched control no
    // longer answers HELD, and the order of queries matters.
    WA,
};

}  // namespace wh::controls
