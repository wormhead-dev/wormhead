// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/world/wind_bar_draw.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/clipped.hh>

#include <algorithm>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

// The bar's frame is two pixels wide; the arrows run 13 rows from row 2,
// the needle's ends on rows 2 and 15 (14 on the right).
constexpr std::int32_t FRAME = 2;
constexpr std::int32_t ARROW_ROWS = 13;
constexpr std::int32_t NEEDLE_BOTTOM_LEFT = 15;
constexpr std::int32_t NEEDLE_BOTTOM_RIGHT = 14;
// The bar stands 18 pixels in from the view's right edge and 6 up from the
// height it stands on (both halved: it is centred in the gap), and slides
// 32 pixels down while it hides.
constexpr std::int32_t RIGHT_MARGIN = 0x12;
constexpr std::int32_t BOTTOM_MARGIN = 6;
constexpr std::int32_t SLIDE_SHIFT = 5;
// The needle swings three times the wind, kept to one either way.
constexpr std::int32_t NEEDLE_GAIN = 3;
constexpr std::int32_t NEEDLE_REACH = 0x10000;
constexpr std::int32_t NEEDLE_INSET = 4;
// The arrows' scroll: ((phase * 8) >> 16) & 7 pixels.
constexpr std::int32_t ARROW_SCROLL_SCALE = 8;
constexpr std::int32_t ARROW_SCROLL_MASK = 7;
constexpr renderer::SortKey BAR_KEY{0x10};
constexpr std::int32_t COPY_MODE = 0;

}  // namespace

// The landscape entity's wind bar frame.
void draw_wind_bar_frame(renderer::IndexedSurface& bar, std::int32_t background_colour, std::int32_t frame_colour) {
    constexpr std::int32_t CORNER_COLOUR = 0;
    const std::int32_t right = bar.width() - 1;
    const std::int32_t bottom = bar.height() - 1;
    renderer::fill_rect_clipped(bar, 0, 0, bar.width(), bar.height(), background_colour);
    renderer::fill_row_clipped(bar, 1, right, 0, frame_colour);
    renderer::fill_row_clipped(bar, 1, right, bottom, frame_colour);
    renderer::fill_column_clipped(bar, 0, 1, bottom, frame_colour);
    renderer::fill_column_clipped(bar, right, 1, bottom, frame_colour);
    renderer::fill_column_clipped(bar, right / 2, 0, bottom, frame_colour);
    bar.put_pixel(1, 1, frame_colour);
    bar.put_pixel(right - 1, 1, frame_colour);
    bar.put_pixel(1, bottom - 1, frame_colour);
    bar.put_pixel(right - 1, bottom - 1, frame_colour);
    bar.put_pixel(0, 0, CORNER_COLOUR);
    bar.put_pixel(right, 0, CORNER_COLOUR);
    bar.put_pixel(0, bottom, CORNER_COLOUR);
    bar.put_pixel(right, bottom, CORNER_COLOUR);
}

// The landscape entity's wind bar.
std::expected<void, WindBarDrawError> draw_wind_bar(const WindBarScene& scene, renderer::IndexedSurface& bar,
                                                    renderer::DrawList& list) {
    const std::int32_t width = bar.width();
    const std::int32_t height = bar.height();
    const std::int32_t x =
        wrapping_mul(wrapping_sub(wrapping_sub(scene.view_width, width), RIGHT_MARGIN), 1 << Fixed::WHOLE_SHIFT) / 2;
    const std::int32_t y = wrapping_add(
        wrapping_mul(wrapping_sub(wrapping_sub(scene.view_height, height), BOTTOM_MARGIN), 1 << Fixed::WHOLE_SHIFT) / 2,
        wrapping_mul(wrapping_sub(NEEDLE_REACH, scene.slide.raw()), 1 << SLIDE_SHIFT));
    const std::int32_t swing = std::clamp(wrapping_mul(scene.wind.raw(), NEEDLE_GAIN), -NEEDLE_REACH, NEEDLE_REACH);
    const std::int32_t centre = width / 2;
    const std::int32_t needle = centre + ((wrapping_mul(width - NEEDLE_INSET, swing) >> Fixed::WHOLE_SHIFT) / 2);
    const std::int32_t scroll =
        (wrapping_mul(scene.arrow_phase, ARROW_SCROLL_SCALE) >> Fixed::WHOLE_SHIFT) & ARROW_SCROLL_MASK;

    renderer::fill_rect_clipped(bar, FRAME, FRAME, width - FRAME, height - FRAME, scene.background_colour);
    renderer::fill_column_clipped(bar, centre, 0, height, scene.centre_colour);
    const auto arrows = [&](std::int32_t left, std::int32_t span, const renderer::ImageView& strip,
                            std::int32_t source_x, std::int32_t end_row) -> bool {
        if (!renderer::blit_rect(bar, {.x = left,
                                       .y = FRAME,
                                       .width = span,
                                       .height = ARROW_ROWS,
                                       .source = strip,
                                       .source_x = source_x,
                                       .source_y = 0,
                                       .table = nullptr,
                                       .transform = COPY_MODE})) {
            return false;
        }

        bar.put_pixel(needle, FRAME, scene.background_colour);
        bar.put_pixel(needle, end_row, scene.background_colour);
        return true;
    };

    if (needle < centre - 1 && !arrows(needle, centre - needle - 1, scene.left_arrows, scroll, NEEDLE_BOTTOM_LEFT)) {
        return std::unexpected(WindBarDrawError::ARROWS_TOO_SMALL);
    }

    if (needle > centre + 2 &&
        !arrows(centre + 2, needle - centre - 1, scene.right_arrows, scroll ^ ARROW_SCROLL_MASK, NEEDLE_BOTTOM_RIGHT)) {
        return std::unexpected(WindBarDrawError::ARROWS_TOO_SMALL);
    }

    list.push(renderer::ScreenImage{.key = BAR_KEY,
                                    .x = Fixed::from_raw(x),
                                    .y = Fixed::from_raw(y),
                                    .image = scene.bar_image,
                                    .source_top = 0,
                                    .source_right = width,
                                    .source_bottom = height,
                                    .blit_flags = 0});
    return {};
}

}  // namespace wh::renderer::match_view
