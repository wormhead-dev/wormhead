// SPDX-License-Identifier: GPL-3.0-or-later
// The drain: a frame's draw list turned into the display-driver calls WA.exe
// makes for it, in the order it makes them.
#pragma once

#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/resolve/camera.hh>
#include <wh/renderer/resolve/driver_call.hh>

#include <expected>
#include <vector>

namespace wh::renderer {

enum class DrainError {
    // A record's depth puts depth + 0x1000000 in 1..512, where the depth
    // factor's division overflows: the game stops with an error
    // there.
    DEPTH_DIVIDE_FAULT,
};

// Sorts the records by key in the game's order, walks them from the last to
// the first, projects each through the camera and returns the driver calls it
// makes. A record whose projection is refused (depth + 0x1000000 not positive)
// makes no call; a polyline stops at the first vertex whose projection is
// refused. `call_keys`, when given, is made each call's record's key, call by
// call, and `call_types` each call's record's type.
[[nodiscard]] std::expected<std::vector<driver::Call>, DrainError> drain(const DrawList& list, const Camera& camera,
                                                                         std::vector<SortKey>* call_keys = nullptr,
                                                                         std::vector<RecordType>* call_types = nullptr);

}  // namespace wh::renderer
