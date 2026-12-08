// SPDX-License-Identifier: GPL-3.0-or-later
// The cursor of a weapon aimed at a point, in
// 16.16: each machine's own, outside the sync stream.
#pragma once

#include <wh/math/fixed.hh>

namespace wh::sim {

struct MatchCursor {
    math::Fixed x{};
    math::Fixed y{};

    friend bool operator==(const MatchCursor&, const MatchCursor&) = default;
};

}  // namespace wh::sim
