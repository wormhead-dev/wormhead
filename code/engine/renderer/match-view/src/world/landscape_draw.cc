// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/world/landscape_draw.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;
using renderer::FillArea;
using renderer::LayerSprite;
using renderer::SortKey;

// The water's rows: six, from two in front of the land (row -2) to three
// behind; each 20 pixels above the one in front, the front row 4 pixels
// above the water line.
constexpr std::int32_t FIRST_ROW = -2;
constexpr std::int32_t LAST_ROW = 3;
constexpr std::int32_t ROW_RISE = 20;
constexpr std::int32_t ROW_LIFT = 4;
// Each row's own depth for its X projection: (20 * row - 10) pixels.
constexpr std::int32_t ROW_DEPTH_STEP = 20;
constexpr std::int32_t ROW_DEPTH_OFFSET = 10;
// The waves move 0x7AE (16.16) of a cycle a step, and each row is a fifth
// of a cycle (0x3333) ahead of the one in front.
constexpr std::int32_t WAVE_SPEED = 0x7AE;
constexpr std::int32_t ROW_PHASE_STEP = 0x3333;
constexpr std::int32_t PHASE_MASK = 0xFFFF;
// The water's layer.spr and back.spr, tiled.
constexpr std::uint32_t TILED = 0x10000;
constexpr std::uint32_t WATER_ROWS = TILED | std::uint32_t{std::to_underlying(ids::Sprite::LAYER)};
constexpr std::uint32_t BACK_SPR = TILED | std::uint32_t{std::to_underlying(ids::Sprite::BACK)};
// back.spr stands 124 pixels above the map's bottom.
constexpr std::int32_t BACK_SPR_RISE = 0x7C;

constexpr SortKey FRONT_ROWS_KEY{0x20000};
constexpr SortKey BACK_ROWS_KEY{0x1A0000};
constexpr SortKey BACK_SPR_KEY{0x1A0013};
constexpr SortKey WATER_BAND_KEY{0x1A0004};
constexpr SortKey WATER_FRONT_KEY{0x20001};
constexpr SortKey WATER_BODY_KEY{0x170000};
constexpr SortKey SKY_KEY{0x1B0000};
constexpr SortKey SKY_TOP_KEY{0x1B0001};
// The fill behind the sky gradient's strips, just in front of them.
constexpr SortKey GRADIENT_BACKING_KEY{0x1AFC18};

// The detail levels each part needs.
constexpr std::int32_t BACK_ROWS_DETAIL = 2;
constexpr std::int32_t GRADIENT_DETAIL = 3;
constexpr std::int32_t BACK_SPR_DETAIL = 5;

// The sky gradient's strips scroll at depth 100, or at depth 4 and fixed to
// the screen's left edge when its parallax is off.
constexpr Fixed GRADIENT_DEPTH = Fixed::from_int(100);
constexpr Fixed FIXED_GRADIENT_DEPTH = Fixed::from_int(4);
// The banded sky's bands share the map's height and 220 pixels more, from
// 256 pixels above the map's top.
constexpr std::int32_t BAND_EXTRA = 0xDC;
constexpr std::int32_t BAND_RISE = 0x100;
constexpr Fixed SKY_CEILING = Fixed::from_int(-256);
// The water: a 44-pixel band behind the land, a 44-pixel strip in front of
// it from 4 above the water line, and the body below.
constexpr std::int32_t WATER_BAND_HEIGHT = 0x2C;
constexpr std::int32_t WATER_FRONT_DEPTH = 40;

// The unbounded edges FillArea keeps unprojected.
constexpr Fixed UNBOUNDED_LOW = Fixed::from_raw(std::numeric_limits<std::int32_t>::min());
constexpr Fixed UNBOUNDED_HIGH = Fixed::from_raw(std::numeric_limits<std::int32_t>::max());

Fixed whole(std::int32_t pixels) { return Fixed::from_raw(wrapping_mul(pixels, 0x10000)); }

void draw_water_rows(const LandscapeScene& scene, renderer::DrawList& list) {
    // The waves' phase, moved on by the display's place between steps.
    const auto waves = static_cast<std::int32_t>((static_cast<std::int64_t>(WAVE_SPEED) * scene.between_steps) >> 16);
    const std::int32_t phase = wrapping_add(waves, scene.wave_phase);
    const Fixed centre = whole(scene.map_width / 2);

    for (std::int32_t row = FIRST_ROW; row <= LAST_ROW; ++row) {
        const Fixed y = whole(wrapping_sub(wrapping_sub(scene.water_line, ROW_RISE * row), ROW_LIFT));
        const Fixed depth = whole((ROW_DEPTH_STEP * row) - ROW_DEPTH_OFFSET);
        const std::int32_t row_phase = wrapping_add(row * ROW_PHASE_STEP, phase) & PHASE_MASK;
        const auto layer = [&](SortKey key, Fixed at_y, std::uint32_t sprite, std::int32_t sprite_phase) {
            list.push(LayerSprite{.key = key,
                                  .projection = LayerSprite::OVERRIDE_X,
                                  .x = centre,
                                  .y = at_y,
                                  .override_depth = depth,
                                  .sprite = sprite,
                                  .phase = sprite_phase});
        };

        if (row <= 0) {
            // In front of the land: only the middle row at the lowest detail.
            if (scene.detail != 0 || row == 0) {
                layer(SortKey{std::to_underlying(FRONT_ROWS_KEY) + row}, y, WATER_ROWS, row_phase);
            }
        } else if (scene.detail >= BACK_ROWS_DETAIL && row < LAST_ROW) {
            layer(SortKey{std::to_underlying(BACK_ROWS_KEY) + row}, y, WATER_ROWS, row_phase);
        } else if (scene.detail >= BACK_SPR_DETAIL) {
            // Only the last row gets here at this detail: back.spr in its
            // place.
            layer(BACK_SPR_KEY, whole(wrapping_sub(scene.map_height, BACK_SPR_RISE)), BACK_SPR, 0);
        }
    }
}

std::expected<void, LandscapeDrawError> draw_sky(const LandscapeScene& scene, renderer::DrawList& list) {
    if (scene.detail >= GRADIENT_DETAIL && !scene.sky_in_bands) {
        push_sky_gradient(scene.sky_gradient, scene.sky_bands.front(), scene.sky_fixed, list);
        return {};
    }

    if (scene.detail >= BACK_ROWS_DETAIL) {
        // The bands, each a share of the map's height.
        if (scene.sky_band_count == 0) {
            return std::unexpected(LandscapeDrawError::NO_SKY_BANDS);
        }

        const std::int32_t share = wrapping_add(scene.map_height, BAND_EXTRA) / scene.sky_band_count;
        Fixed top = SKY_CEILING;
        Fixed bottom = whole(wrapping_sub(share, BAND_RISE));
        // The entity never holds more than 20 colours; a larger count draws 20.
        const auto bands = std::min(static_cast<std::size_t>(std::max(scene.sky_band_count, 0)), MAX_SKY_BANDS);
        for (std::size_t band = 0; band < bands; ++band) {
            list.push(FillArea{.key = SKY_KEY,
                               .colour = scene.sky_bands[band],
                               .left = scene.map_left,
                               .top = top,
                               .right = scene.map_right,
                               .bottom = bottom,
                               .depth = Fixed{}});
            top = Fixed::from_raw(wrapping_add(top.raw(), whole(share).raw()));
            bottom = Fixed::from_raw(wrapping_add(bottom.raw(), whole(share).raw()));
        }

        list.push(FillArea{.key = SKY_TOP_KEY,
                           .colour = scene.sky_bands.front(),
                           .left = scene.map_left,
                           .top = scene.map_top,
                           .right = scene.map_right,
                           .bottom = SKY_CEILING,
                           .depth = Fixed{}});
        return {};
    }

    list.push(FillArea{.key = SKY_KEY,
                       .colour = scene.transparent_capture ? 0 : scene.backdrop_colour,
                       .left = scene.map_left,
                       .top = scene.map_top,
                       .right = scene.map_right,
                       .bottom = scene.map_bottom,
                       .depth = Fixed{}});
    return {};
}

void draw_water(const LandscapeScene& scene, renderer::DrawList& list) {
    const auto fill = [&](SortKey key, Fixed top, Fixed bottom) {
        list.push(FillArea{.key = key,
                           .colour = scene.water_colour,
                           .left = scene.map_left,
                           .top = top,
                           .right = scene.map_right,
                           .bottom = bottom,
                           .depth = Fixed{}});
    };

    if (scene.detail >= BACK_ROWS_DETAIL) {
        fill(WATER_BAND_KEY, whole(wrapping_sub(scene.water_line, WATER_BAND_HEIGHT)), whole(scene.water_line));
    }

    const Fixed surface = whole(wrapping_sub(scene.water_line, ROW_LIFT));

    if (scene.detail == 0) {
        fill(WATER_BODY_KEY, surface, UNBOUNDED_HIGH);
        return;
    }

    const Fixed strip_end = whole(wrapping_add(scene.water_line, WATER_FRONT_DEPTH));
    fill(WATER_FRONT_KEY, surface, strip_end);
    fill(WATER_BODY_KEY, strip_end, UNBOUNDED_HIGH);
}

}  // namespace

void push_sky_gradient(renderer::ImageId image, std::int32_t first_colour, bool fixed, renderer::DrawList& list) {
    const Fixed depth = fixed ? FIXED_GRADIENT_DEPTH : GRADIENT_DEPTH;
    list.push(renderer::TiledBackground{.depth = depth, .image = image, .screen_anchored = fixed});
    list.push(FillArea{.key = GRADIENT_BACKING_KEY,
                       .colour = first_colour,
                       .left = UNBOUNDED_LOW,
                       .top = UNBOUNDED_LOW,
                       .right = UNBOUNDED_HIGH,
                       .bottom = SKY_CEILING,
                       .depth = depth});
}

// The landscape entity's drawing.
std::expected<void, LandscapeDrawError> draw_landscape(const LandscapeScene& scene, renderer::DrawList& list) {
    list.push(renderer::Landscape{.x = scene.land_x, .y = scene.land_y, .max_height = scene.water_line});
    draw_water_rows(scene, list);

    if (const auto sky = draw_sky(scene, list); !sky) {
        return sky;
    }

    draw_water(scene, list);
    return {};
}

}  // namespace wh::renderer::match_view
