// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/cpu/surface_raster.hh>

#include <wh/math/wrapping.hh>
#include <wh/renderer/raster/rows.hh>

#include <algorithm>
#include <cstdint>

namespace wh::renderer::cpu {

using math::wrapping_add;
using math::wrapping_sub;

void SurfaceRaster::fill(const ClipRect& area, std::int32_t colour) {
    for (std::int32_t y = area.top; y < area.bottom; ++y) {
        surface_->fill_run(area.left, y, area.right - area.left, colour);
    }
}

void SurfaceRaster::dither(const BlitRequest& request, std::uint32_t parity) {
    if (request.width <= 0 || request.height <= 0) {
        return;
    }

    // Only the rectangle's pixels inside the clip rectangle can be written,
    // and its ends cannot wrap into it, which lies at or right of 0: visit
    // just those, in the same order. The range is worked out in 64 bits: a
    // rectangle far left of or above the clip starts past 32 bits' reach,
    // and the range is then empty.
    const ClipRect& clip = surface_->clip();
    const std::int64_t first_column = std::max<std::int64_t>(0, std::int64_t{clip.left} - request.x);
    const std::int64_t end_column = std::min<std::int64_t>(request.width, std::int64_t{clip.right} - request.x);
    const std::int64_t first_row = std::max<std::int64_t>(0, std::int64_t{clip.top} - request.y);
    const std::int64_t end_row = std::min<std::int64_t>(request.height, std::int64_t{clip.bottom} - request.y);
    for (std::int64_t row64 = first_row; row64 < end_row; ++row64) {
        for (std::int64_t column64 = first_column; column64 < end_column; ++column64) {
            // Below the width and height, so inside 32 bits.
            const auto column = static_cast<std::int32_t>(column64);
            const auto row = static_cast<std::int32_t>(row64);
            const std::int32_t x = wrapping_add(request.x, column);
            const std::int32_t y = wrapping_add(request.y, row);
            const auto bits = static_cast<std::uint32_t>(x) ^ static_cast<std::uint32_t>(y) ^ parity;
            if ((bits & 1U) == 0) {
                continue;
            }

            const std::int32_t source_x = wrapping_add(request.source_x, column);
            const std::int32_t source_y = wrapping_add(request.source_y, row);
            if (source_x < 0 || source_x >= request.source.width || source_y < 0 || source_y >= request.source.height) {
                continue;
            }

            const std::uint8_t pixel = request.source.at(source_x, source_y).value_or(0);
            if (pixel != 0) {
                surface_->put_pixel(x, y, pixel);
            }
        }
    }
}

bool SurfaceRaster::blit_surface(const SurfaceBlit& request) {
    const ClipRect& clip = surface_->clip();
    const std::int32_t right_edge = wrapping_add(request.x, request.width);
    const std::int32_t bottom_edge = wrapping_add(request.y, request.height);
    if (request.x >= clip.right || right_edge <= clip.left || request.y >= clip.bottom || bottom_edge <= clip.top) {
        return true;
    }

    const std::int32_t left = std::max(request.x, clip.left);
    const std::int32_t right = std::min(right_edge, clip.right);
    const std::int32_t top = std::max(request.y, clip.top);
    const std::int32_t bottom = std::min(bottom_edge, clip.bottom);
    if (left >= right) {
        return true;
    }

    // Row by row; a row that leaves the surface's bytes is the fault.
    for (std::int32_t row = top; row < bottom; ++row) {
        const auto source =
            request.source.row(wrapping_sub(left, request.x), wrapping_sub(row, request.y), right - left);
        if (!source) {
            return false;
        }

        const std::span<std::uint8_t> target = surface_->row(left, row, right - left);

        if (request.keyed) {
            key_row(*source, target);
        } else {
            std::ranges::copy(*source, target.begin());
        }
    }

    return true;
}

}  // namespace wh::renderer::cpu
