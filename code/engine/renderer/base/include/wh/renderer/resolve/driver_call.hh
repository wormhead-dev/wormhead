// SPDX-License-Identifier: GPL-3.0-or-later
// The calls WA.exe's drain makes on the match's display driver, one struct for
// each kind of call, with the arguments as the drain computes them. They are
// the drain's output and the lowering's input, and they were checked one by one
// against the calls WA.exe's own drain makes. Like the records they share one
// header, as the alternatives of `driver::Call`.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/image_id.hh>

#include <cstdint>
#include <variant>

namespace wh::renderer::driver {

// A rectangle in whole pixels, relative to the view centre; an unbounded edge
// arrives as -0x8000 (left, top) or 0x7FFF (right, bottom) after the drain's
// shift.
struct FillRect {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;
    std::int32_t colour = 0;

    friend constexpr bool operator==(const FillRect&, const FillRect&) = default;
};

// Part of a picture centred on a view-relative 16.16 position.
struct DrawImage {
    math::Fixed x{};
    math::Fixed y{};
    ImageId image{};
    std::int32_t source_left = 0;
    std::int32_t source_top = 0;
    std::int32_t source_right = 0;
    std::int32_t source_bottom = 0;
    std::uint32_t blit_flags = 0;

    friend constexpr bool operator==(const DrawImage&, const DrawImage&) = default;
};

// A sprite frame at a view-relative 16.16 position.
struct DrawSprite {
    math::Fixed x{};
    math::Fixed y{};
    std::uint32_t sprite = 0;
    std::int32_t phase = 0;

    friend constexpr bool operator==(const DrawSprite&, const DrawSprite&) = default;
};

// One line segment in one colour, 16.16 view-relative.
struct DrawLine {
    math::Fixed x0{};
    math::Fixed y0{};
    math::Fixed x1{};
    math::Fixed y1{};
    std::int32_t colour = 0;

    friend constexpr bool operator==(const DrawLine&, const DrawLine&) = default;
};

// One line segment in two colours.
struct DrawTwoColourLine {
    math::Fixed x0{};
    math::Fixed y0{};
    math::Fixed x1{};
    math::Fixed y1{};
    std::int32_t colour_a = 0;
    std::int32_t colour_b = 0;

    friend constexpr bool operator==(const DrawTwoColourLine&, const DrawTwoColourLine&) = default;
};

// A 2x2 dot in the fill colour inside a ring of eight outline pixels, at whole
// view-relative pixels.
struct DrawOutlinedDot {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t fill_colour = 0;
    std::int32_t outline_colour = 0;

    friend constexpr bool operator==(const DrawOutlinedDot&, const DrawOutlinedDot&) = default;
};

// The sky strips from whole pixels.
struct BlitTiledBackground {
    std::int32_t x = 0;
    std::int32_t y = 0;
    ImageId image{};

    friend constexpr bool operator==(const BlitTiledBackground&, const BlitTiledBackground&) = default;
};

// The landscape's cells, down to `max_height`, from a 16.16 view-relative
// position.
struct BlitLandscape {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t max_height = 0;
    std::uint32_t mode = 0;

    friend constexpr bool operator==(const BlitLandscape&, const BlitLandscape&) = default;
};

using Call = std::variant<FillRect, DrawImage, DrawSprite, DrawLine, DrawTwoColourLine, DrawOutlinedDot,
                          BlitTiledBackground, BlitLandscape>;

}  // namespace wh::renderer::driver
