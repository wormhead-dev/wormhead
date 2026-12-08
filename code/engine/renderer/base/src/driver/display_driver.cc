// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/driver/display_driver.hh>

#include <raster/stamps.hh>

#include <wh/math/wrapping.hh>
#include <wh/renderer/raster/lines.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>

namespace wh::renderer {

namespace {

using math::Fixed;
using math::wrapping_add;

// The backend's name for each line fault, in LineFault's order.
constexpr std::array<RasterError, 2> LINE_ERRORS{RasterError::LINE_DIVIDE_FAULT, RasterError::LINE_RUNAWAY};

RasterError raster_error(LineFault fault) { return LINE_ERRORS[static_cast<std::size_t>(std::to_underlying(fault))]; }

}  // namespace

// The masked sprites' buffer: the display driver makes it when it is created, 8
// bits, 128 by 128.
constexpr std::int32_t MASK_SIZE = 128;

DisplayDriver::DisplayDriver(Raster& raster, const SpriteSource& sprites, const ImageSource& images)
    : raster_(raster)
    , sprites_(sprites)
    , images_(images)
    , mask_(MASK_SIZE, MASK_SIZE) {}

void DisplayDriver::set_blend_tables(const BlendTable& gamma, const BlendTable& linear, std::uint8_t mask_row) {
    tables_ = {gamma, linear};
    mask_row_ = mask_row;
}

void DisplayDriver::set_view_centre(Fixed x, Fixed y) {
    centre_x_ = x.whole();
    centre_y_ = y.whole();
}

void DisplayDriver::set_clip_rect(Fixed left, Fixed top, Fixed right, Fixed bottom) {
    raster_.set_clip({.left = std::max(left.whole(), 0),
                      .top = std::max(top.whole(), 0),
                      .right = std::min(right.whole(), raster_.width()),
                      .bottom = std::min(bottom.whole(), raster_.height())});
}

// The driver's rectangle fill, then the surface's.
std::expected<void, RasterError> DisplayDriver::fill(const driver::FillRect& call) {
    const ClipRect& clip = raster_.clip();
    std::int32_t left = wrapping_add(call.left, centre_x_);
    std::int32_t right = wrapping_add(call.right, centre_x_);
    std::int32_t top = wrapping_add(call.top, centre_y_);
    std::int32_t bottom = wrapping_add(call.bottom, centre_y_);
    if (right <= clip.left || bottom <= clip.top || left >= clip.right || top >= clip.bottom) {
        return {};
    }

    left = std::max(left, clip.left);
    top = std::max(top, clip.top);
    right = std::min(right, clip.right);
    bottom = std::min(bottom, clip.bottom);
    const std::int32_t width = right - left;
    if (width < 0 && bottom > top) {
        return std::unexpected(RasterError::INVERTED_FILL);
    }

    raster_.fill({.left = left, .top = top, .right = right, .bottom = bottom}, call.colour);
    return {};
}

std::expected<void, RasterError> DisplayDriver::draw(const driver::Call& call) {
    // The view centre in 16.16, added to the lines' ends.
    const auto shifted = [&](Fixed x, Fixed y) {
        return SurfacePoint{Fixed::from_raw(wrapping_add(x.raw(), Fixed::from_int(centre_x_).raw())),
                            Fixed::from_raw(wrapping_add(y.raw(), Fixed::from_int(centre_y_).raw()))};
    };
    const auto lines_drawn = [](std::expected<void, LineFault> drawn) -> std::expected<void, RasterError> {
        if (!drawn) {
            return std::unexpected(raster_error(drawn.error()));
        }

        return {};
    };

    if (const auto* fill = std::get_if<driver::FillRect>(&call)) {
        return this->fill(*fill);
    }

    if (const auto* sprite = std::get_if<driver::DrawSprite>(&call)) {
        return draw_sprite(*sprite);
    }

    if (const auto* image = std::get_if<driver::DrawImage>(&call)) {
        return draw_image(*image);
    }

    if (const auto* line = std::get_if<driver::DrawLine>(&call)) {
        return lines_drawn(draw_line(raster_, shifted(line->x0, line->y0), shifted(line->x1, line->y1), line->colour));
    }

    if (const auto* line = std::get_if<driver::DrawTwoColourLine>(&call)) {
        return lines_drawn(draw_two_colour_line(raster_, shifted(line->x0, line->y0), shifted(line->x1, line->y1),
                                                line->colour_a, line->colour_b));
    }

    if (const auto* dot = std::get_if<driver::DrawOutlinedDot>(&call)) {
        // The outline, then the core.
        const std::int32_t x = wrapping_add(centre_x_, dot->x);
        const std::int32_t y = wrapping_add(centre_y_, dot->y);

        for (const PixelOffset& offset : DOT_OUTLINE) {
            raster_.put_pixel(wrapping_add(x, offset.x), wrapping_add(y, offset.y), dot->outline_colour);
        }

        for (const PixelOffset& offset : DOT_CORE) {
            raster_.put_pixel(wrapping_add(x, offset.x), wrapping_add(y, offset.y), dot->fill_colour);
        }

        return {};
    }

    if (const auto* sky = std::get_if<driver::BlitTiledBackground>(&call)) {
        return draw_sky(*sky);
    }

    return draw_landscape(std::get<driver::BlitLandscape>(call));
}

}  // namespace wh::renderer
