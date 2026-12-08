// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::Camera -- the four-word camera snapshot the frame builds before
// the drain and hands to every projection: the view position with the
// wind-driven shake already added, and the parallax anchor (set to the map
// centre at match setup), which only the parallax projection reads.
#pragma once

#include <wh/math/fixed.hh>

namespace wh::renderer {

struct Camera {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed anchor_x{};
    math::Fixed anchor_y{};
};

}  // namespace wh::renderer
