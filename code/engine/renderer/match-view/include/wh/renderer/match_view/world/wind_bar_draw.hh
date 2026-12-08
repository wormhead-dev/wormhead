// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::draw_wind_bar -- the landscape entity's wind bar
// (drawn every frame): the bar's picture redrawn for the current wind (its
// inside cleared, the centre line, the arrow strip scrolled out from the centre
// to the needle) and pushed as a screen picture at the bottom right, slid down
// while it hides.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <cstdint>
#include <expected>

namespace wh::renderer::match_view {

struct WindBarScene {
    // The wind the background reacts to, 16.16.
    math::Fixed wind{};
    // The arrows' scroll phase.
    std::int32_t arrow_phase = 0;
    // How far the bar has slid in, 16.16 (1: shown).
    math::Fixed slide{};

    // The view's width and the height the bar stands on, whole pixels.
    std::int32_t view_width = 0;
    std::int32_t view_height = 0;
    // The bar's inside and the needle's ends, and the centre line.
    std::int32_t background_colour = 0;
    std::int32_t centre_colour = 0;
    // The arrow strips, pointing left and right (13 rows).
    renderer::ImageView left_arrows{};
    renderer::ImageView right_arrows{};
    // The bar's picture, as the screen picture names it.
    renderer::ImageId bar_image{};
};

enum class WindBarDrawError : std::uint8_t {
    // An arrow strip whose rows end before the blit's: WA.exe reads past it.
    ARROWS_TOO_SMALL,
};

// The bar's frame (drawn once as the landscape entity starts): the picture
// filled with the background colour, a one-pixel border and a centre line in
// the frame colour, the corners cut: the outer ones colour 0, the inner ones
// the frame's.
void draw_wind_bar_frame(renderer::IndexedSurface& bar, std::int32_t background_colour, std::int32_t frame_colour);

// Redraws `bar` (the wind bar's picture, clipped to its own clip rectangle) and
// pushes the record the game pushes into `list`.
[[nodiscard]] std::expected<void, WindBarDrawError> draw_wind_bar(const WindBarScene& scene,
                                                                  renderer::IndexedSurface& bar,
                                                                  renderer::DrawList& list);

}  // namespace wh::renderer::match_view
