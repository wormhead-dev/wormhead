// SPDX-License-Identifier: GPL-3.0-or-later
// What the camera follows, as the match keeps it for a frontend (outside
// the sync stream). For each of fourteen reasons, 0 the most
// wanted, the match grows the box of the places it saw for that reason
// since the reason's boxes were last cleared; and it may set one box
// straight. Message PRESENTATION, a frontend's, picks the box to look at: the set box,
// or the first box of a reason no less wanted than the last one it looked
// at, which it forgets after 50 frames.
#pragma once

#include <wh/math/fixed.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

inline constexpr std::size_t FOCUS_REASON_COUNT = 14;

// A box of places, in 16.16; empty until the first place.
struct FocusBox {
    std::int32_t used = 0;
    math::Fixed left;
    math::Fixed top;
    math::Fixed right;
    math::Fixed bottom;

    friend bool operator==(const FocusBox&, const FocusBox&) = default;
};

struct CameraFocus {
    // The least wanted reason the camera looks at, set by each
    // clearing and by a reload (14); message PRESENTATION moves it on as it picks. -1
    // from the match's start.
    std::int32_t level = -1;
    FocusBox set;
    std::array<FocusBox, FOCUS_REASON_COUNT> by_reason{};

    // The boxes, which only the match writes; the level is also the
    // frontend's pick's (message PRESENTATION), so WA.exe's can be ahead of the match's.
    friend bool operator==(const CameraFocus& left, const CameraFocus& right) {
        return left.set == right.set && left.by_reason == right.by_reason;
    }
};

}  // namespace wh::sim
