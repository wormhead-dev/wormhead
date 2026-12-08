// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's clipped fills on a picture, as WA.exe draws them: a rectangle,
// a row and a column, each clipped to the surface's clip rectangle and drawing
// nothing when empty or wholly outside it.
#pragma once

#include <wh/renderer/raster/indexed_surface.hh>

#include <cstdint>

namespace wh::renderer {

// The half-open rectangle [left, right) x [top, bottom).
void fill_rect_clipped(IndexedSurface& surface, std::int32_t left, std::int32_t top, std::int32_t right,
                       std::int32_t bottom, std::int32_t colour);

// Row `y` from `left` up to `right`.
void fill_row_clipped(IndexedSurface& surface, std::int32_t left, std::int32_t right, std::int32_t y,
                      std::int32_t colour);

// Column `x` from `top` down to `bottom`.
void fill_column_clipped(IndexedSurface& surface, std::int32_t x, std::int32_t top, std::int32_t bottom,
                         std::int32_t colour);

}  // namespace wh::renderer
