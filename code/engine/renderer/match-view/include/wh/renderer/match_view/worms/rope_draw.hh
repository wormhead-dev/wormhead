// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's ninja rope: the rope flying out while the worm
// fires it, the tip (ropetip.spr) at its end, and the rope once it holds: the
// cuff (ropecuff.spr) where it holds, then 8-pixel links bent by each link's
// turn, back to the worm.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>

#include <cstdint>
#include <span>

namespace wh::renderer::match_view {

struct RopeShotScene {
    math::Fixed x{};
    math::Fixed y{};
    bool flying = false;
    std::int32_t angle = 0;           // 0x10000 a whole turn
    std::int32_t length = 0;          // 16.16
    std::int32_t between_frames = 0;
    std::int32_t logic_version = 0;
    std::int32_t colour_a = 0;
    std::int32_t colour_b = 0;
};

// The rope 20 pixels a frame between steps longer than it is. From logic
// version 287 a rope whose end would wrap past 2^31 stops where it would, and
// its tip is not drawn. Where only its downward reach wraps, WA.exe stops it at
// an unset point; here it stops at the worm.
void draw_rope_shot(const RopeShotScene& worm, renderer::DrawList& list);

struct RopeScene {
    bool holding = false;
    math::Fixed anchor_x{};
    math::Fixed anchor_y{};
    // Each link's turn (the second word of each link's record); the first is
    // read for the cuff even when there are no links.
    std::span<const std::int32_t> turns{};
    std::int32_t links = 0;
    math::Fixed x{};         // the worm's end
    math::Fixed y{};
    std::int32_t colour_a = 0;
    // Set, the rope is in two colours with a corner at every link; clear, in
    // colour_a alone with a corner only where it turns.
    std::int32_t colour_b = 0;
};

// The rope's drawing once it holds.
void draw_rope(const RopeScene& rope, renderer::DrawList& list);

}  // namespace wh::renderer::match_view
