// SPDX-License-Identifier: GPL-3.0-or-later
// The entity collision shapes, as the match's start cuts them
// out of the game's pictures: eight fixed rectangles of masks.img (subtypes
// 2..9) and a centred crop of each of the 32 aim-arrow pictures
// arrow00.img..arrow31.img (subtypes 10..41). The pictures come from the
// primary Gfx archive; reading them is the caller's.
#pragma once

#include <wh/sim/state/match_setup.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::sim::setup {

// A picture as the shapes read it: width * height bytes, row after row,
// a pixel solid when it is not 0. (WA.exe asks the picture for each
// pixel, which gives 0 outside it.)
struct ShapePicture {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> pixels;

    [[nodiscard]] bool solid(std::int32_t x, std::int32_t y) const;
};

inline constexpr std::size_t AIM_ARROW_COUNT = 32;
inline constexpr std::size_t FIRST_AIM_ARROW_SHAPE = 10;

struct ShapeSources {
    ShapePicture masks;                                    // masks.img
    std::array<ShapePicture, AIM_ARROW_COUNT> aim_arrows;  // arrow00.img..arrow31.img
};

// The shape's shifted construction on each rectangle: the shape's mask is
// the copy shifted by 0 of the 32 it keeps, and its hotspot is relative to
// the rectangle. Subtypes 0 and 1 stay empty; 1 is the landscape's, which
// the setup adds.
[[nodiscard]] std::array<std::optional<CollisionShape>, SHAPE_COUNT> build_collision_shapes(
    const ShapeSources& sources);

// The landscape's masks with the mask: fifteen
// rectangles of masks.img, each copied into a shape 5 pixels larger on every
// side, its hotspot moved with it. Between the rectangles of types 6 and 10
// WA.exe mirrors masks.img's 96 x 32 pixels from (256, 0) into (259, 32),
// for the last three. Only the copied shape is the simulation's; the 11 x 11
// dilation beside it draws the cut's rim.
[[nodiscard]] std::array<std::optional<CollisionShape>, LANDSCAPE_CUT_COUNT> build_landscape_cuts(
    const ShapePicture& masks);

}  // namespace wh::sim::setup
