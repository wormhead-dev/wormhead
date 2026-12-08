// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/worms/rope_draw.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/angle.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/state/rules.hh>

#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t FLIGHT_A_FRAME = 20;
constexpr std::int32_t LINK_LENGTH = 8;
constexpr std::int32_t TIP_TURN = 0x8000;
constexpr std::int32_t CUFF_TURN = 0x8100;
constexpr std::uint32_t ROPE_TIP = std::to_underlying(ids::Sprite::ROPETIP);
constexpr std::uint32_t ROPE_CUFF = std::to_underlying(ids::Sprite::ROPECUFF);
constexpr std::int32_t TIP_KEY = 0x40000;
constexpr std::int32_t CUFF_KEY = 0xDFFFF;
constexpr std::int32_t LARGEST = std::numeric_limits<std::int32_t>::max();

std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

math::Angle angle_of(std::int32_t units) { return math::Angle{static_cast<std::uint16_t>(units)}; }

renderer::PolylineVertex vertex(std::int32_t x, std::int32_t y) {
    return {.x = Fixed::from_raw(x), .y = Fixed::from_raw(y)};
}

}  // namespace

void draw_rope_shot(const RopeShotScene& worm, renderer::DrawList& list) {
    if (!worm.flying) {
        return;
    }

    const std::int32_t start_x = worm.x.raw();
    const std::int32_t start_y = worm.y.raw();
    const std::int32_t sine = math::sine(angle_of(worm.angle)).raw();
    const std::int32_t cosine = math::cosine(angle_of(worm.angle)).raw();
    const std::int32_t length = wrapping_add(wrapping_mul(FLIGHT_A_FRAME, worm.between_frames), worm.length);
    std::int32_t end_x = wrapping_add(start_x, scaled(sine, length));
    std::int32_t end_y = wrapping_add(start_y, scaled(cosine, length));
    bool wrapped = false;

    if (sim::Rules{worm.logic_version}.flying_rope_checks_wrap()) {
        // How many steps of the direction the rope keeps. WA.exe sets it only
        // when the reach across wraps; where only the downward reach wraps it
        // keeps a value it never set, and the rope ends wherever that value
        // points it. Here that value is 0, so such a rope ends at the worm, its
        // tip not drawn: a deterministic choice, the same on every run.
        // WA.exe's own frames of such a rope cannot be compared.
        std::int32_t reach = 0;

        if (sine > 0 && end_x < start_x) {
            wrapped = true;
            reach = wrapping_sub(LARGEST, start_x) / sine;
        }

        if (cosine > 0 && end_y < start_y) {
            const std::int32_t down = wrapping_sub(LARGEST, start_y) / cosine;
            if (wrapped && down < reach) {
                reach = down;
            }

            wrapped = true;
        }

        if (wrapped) {
            end_x = wrapping_add(start_x, wrapping_mul(sine, reach));
            end_y = wrapping_add(start_y, wrapping_mul(cosine, reach));
        }
    }

    static_cast<void>(
        list.push(renderer::TwoColourPolyline{.colour_a = worm.colour_a,
                                              .colour_b = worm.colour_b,
                                              .vertices = {vertex(start_x, start_y), vertex(end_x, end_y)}}));

    if (!wrapped) {
        static_cast<void>(list.push(renderer::WorldSprite{.key = renderer::SortKey{TIP_KEY},
                                                          .x = Fixed::from_raw(end_x),
                                                          .y = Fixed::from_raw(end_y),
                                                          .sprite = ROPE_TIP,
                                                          .phase = wrapping_sub(TIP_TURN, worm.angle)}));
    }
}

void draw_rope(const RopeScene& rope, renderer::DrawList& list) {
    if (!rope.holding) {
        return;
    }

    std::int32_t x = rope.anchor_x.raw();
    std::int32_t y = rope.anchor_y.raw();
    static_cast<void>(list.push(renderer::WorldSprite{.key = renderer::SortKey{CUFF_KEY},
                                                      .x = rope.anchor_x,
                                                      .y = rope.anchor_y,
                                                      .sprite = ROPE_CUFF,
                                                      .phase = wrapping_add(rope.turns.front(), CUFF_TURN)}));
    std::vector<renderer::PolylineVertex> vertices;
    std::int32_t heading = 0;

    for (std::int32_t link = 0; link < rope.links; ++link) {
        const std::int32_t turn = rope.turns[static_cast<std::size_t>(link)];
        if (link == 0 || turn != 0 || rope.colour_b != 0) {
            vertices.push_back(vertex(x, y));
        }

        heading = wrapping_add(heading, turn);
        x = wrapping_add(x, wrapping_mul(LINK_LENGTH, math::sine(angle_of(heading)).raw()));
        y = wrapping_sub(y, wrapping_mul(LINK_LENGTH, math::cosine(angle_of(heading)).raw()));
    }

    vertices.push_back(vertex(rope.x.raw(), rope.y.raw()));

    if (rope.colour_b != 0) {
        static_cast<void>(list.push(
            renderer::TwoColourPolyline{.colour_a = rope.colour_a, .colour_b = rope.colour_b, .vertices = vertices}));
    } else {
        static_cast<void>(list.push(renderer::Polyline{.colour = rope.colour_a, .vertices = vertices}));
    }
}

}  // namespace wh::renderer::match_view
