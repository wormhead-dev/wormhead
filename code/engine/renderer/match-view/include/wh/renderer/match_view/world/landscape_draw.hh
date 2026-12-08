// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::draw_landscape -- the landscape entity's drawing
// (its message-3 handler): the sky behind everything, the water's rows in front
// of and behind the land, back.spr, the water body and the landscape's cells,
// pushed into a frame's draw list in WA.exe's order.
//
// It reads the entity's drawing state (where its cells are, the sky
// gradient's colours, the waves' phase) and the match's (the water line,
// the map's bounds, the detail level, the colours, three [Options]); the
// caller gathers them into a LandscapeScene.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/list/image_id.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>

namespace wh::renderer::match_view {

// The landscape entity keeps at most 20 sky colours.
inline constexpr std::size_t MAX_SKY_BANDS = 20;

struct LandscapeScene {
    // Where the landscape's cells are drawn.
    math::Fixed land_x{};
    math::Fixed land_y{};
    // The map's width, which centres the water's rows.
    std::int32_t map_width = 0;
    // The waves' own phase, which message PRESENTATION advances.
    std::int32_t wave_phase = 0;
    // The sky gradient's distinct colours, top first, for the banded sky, and
    // how many there are. The first colour also backs the gradient's strips,
    // whatever the count.
    std::array<std::int32_t, MAX_SKY_BANDS> sky_bands{};
    std::int32_t sky_band_count = 0;

    // The water line, whole pixels.
    std::int32_t water_line = 0;
    // How far the display has got past the last step, 16.16; the waves move on
    // by it.
    std::int32_t between_steps = 0;
    // The detail level (0: flat sky, no rows behind the land; 2: the banded sky
    // and the back rows; 3: the sky gradient's strips; 5: back.spr).
    std::int32_t detail = 0;
    // The sky gradient's picture.
    renderer::ImageId sky_gradient{};
    // The map's bounds, 16.16.
    math::Fixed map_left{};
    math::Fixed map_right{};
    math::Fixed map_top{};
    math::Fixed map_bottom{};
    // The map's height, whole pixels.
    std::int32_t map_height = 0;
    // The flat sky's colour at the lowest detail.
    std::int32_t backdrop_colour = 0;
    // The water's colour (fill.img's first pixel).
    std::int32_t water_colour = 0;

    // [Options].
    bool sky_in_bands = false;       // DisableSmoothBackgroundGradient
    bool sky_fixed = false;          // DisableBackgroundGradientParallax
    bool transparent_capture = false;  // CaptureTransparentPNGs: the flat sky's colour is 0
};

enum class LandscapeDrawError : std::uint8_t {
    // The banded sky with a band count of 0: WA.exe divides the map's height
    // by it before it looks at it.
    NO_SKY_BANDS,
};

// The sky gradient's records at detail 3 and up: its strips at depth 100 from
// world y -256, and in front of them `first_colour` over everything above; with
// its parallax off (`fixed`) at depth 4, the strips anchored to the screen's
// left edge.
void push_sky_gradient(renderer::ImageId image, std::int32_t first_colour, bool fixed, renderer::DrawList& list);

// The records the landscape pushes, in the game's order, into `list`.
[[nodiscard]] std::expected<void, LandscapeDrawError> draw_landscape(const LandscapeScene& scene,
                                                                     renderer::DrawList& list);

}  // namespace wh::renderer::match_view
