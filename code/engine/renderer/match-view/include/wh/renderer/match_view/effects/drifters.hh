// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's drawing of two match objects that move with the
// match: the scatter ring a blast throws out (kind 25) and the landscape's
// drifting decor (kind 23). Their motion is the match's (message FRAME, the match's
// generator); their message RENDER is here, a world sprite (type 5) ahead by the
// match's own place between frames.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/list/sort_key.hh>

#include <cstdint>

namespace wh::renderer::match_view {

struct ScatterRing {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed speed_x{};
    math::Fixed speed_y{};
    std::int32_t age = 0;      // 16.16: gone at 1.0
    std::int32_t age_step = 0;
    std::uint32_t sprite = 0;
    renderer::SortKey key{};
    math::Fixed lift{};
    // Logic versions 84..131 add the lift to the speed before moving.
    bool lift_first = false;
};

struct Decor {
    renderer::SortKey key{};
    std::int32_t phase = 0;
    std::uint32_t sprite = 0;
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed drift{};
    math::Fixed wind{};        // ten times it adds to the drift
};

// The scatter ring's message RENDER: drawn while young.
void draw_scatter_ring(const ScatterRing& ring, std::int32_t between_frames, renderer::DrawList& list);

// The drifting decor's message RENDER: drawn only at the highest detail level (5).
void draw_decor(const Decor& decor, std::int32_t between_frames, std::int32_t detail, renderer::DrawList& list);

}  // namespace wh::renderer::match_view
