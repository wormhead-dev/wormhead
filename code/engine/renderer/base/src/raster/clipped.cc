// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/raster/clipped.hh>

#include <algorithm>

namespace wh::renderer {

// A clipped rectangle fill.
void fill_rect_clipped(IndexedSurface& surface, std::int32_t left, std::int32_t top, std::int32_t right,
                       std::int32_t bottom, std::int32_t colour) {
    const ClipRect& clip = surface.clip();
    if (left >= right || top >= bottom || left >= clip.right || top >= clip.bottom || right <= clip.left ||
        bottom <= clip.top) {
        return;
    }

    left = std::max(left, clip.left);
    top = std::max(top, clip.top);
    right = std::min(right, clip.right);
    bottom = std::min(bottom, clip.bottom);

    for (std::int32_t y = top; y < bottom; ++y) {
        surface.fill_run(left, y, right - left, colour);
    }
}

// A clipped row.
void fill_row_clipped(IndexedSurface& surface, std::int32_t left, std::int32_t right, std::int32_t y,
                      std::int32_t colour) {
    const ClipRect& clip = surface.clip();
    if (left >= right || y < clip.top || y >= clip.bottom || left >= clip.right || right <= clip.left) {
        return;
    }

    left = std::max(left, clip.left);
    right = std::min(right, clip.right);
    surface.fill_run(left, y, right - left, colour);
}

// A clipped column.
void fill_column_clipped(IndexedSurface& surface, std::int32_t x, std::int32_t top, std::int32_t bottom,
                         std::int32_t colour) {
    const ClipRect& clip = surface.clip();
    if (top >= bottom || x < clip.left || x >= clip.right || top >= clip.bottom || bottom <= clip.top) {
        return;
    }

    for (std::int32_t y = std::max(top, clip.top); y < std::min(bottom, clip.bottom); ++y) {
        surface.put_pixel(x, y, colour);
    }
}

}  // namespace wh::renderer
