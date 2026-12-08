// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/raster/indexed_surface.hh>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace wh::renderer {

IndexedSurface::IndexedSurface(std::int32_t width, std::int32_t height)
    : width_(width)
    , height_(height)
    , stride_(width)
    , owned_(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0)
    , pixels_(owned_)
    , clip_{0, 0, width, height} {
    assert(width >= 0 && height >= 0);
}

IndexedSurface::IndexedSurface(std::int32_t width, std::int32_t height, std::int32_t stride,
                               std::span<std::uint8_t> pixels)
    : width_(width)
    , height_(height)
    , stride_(stride)
    , pixels_(pixels)
    , clip_{0, 0, width, height} {
    assert(width >= 0 && height >= 0 && stride >= width);
    assert(height == 0 || pixels.size() >= (static_cast<std::size_t>(height - 1) * static_cast<std::size_t>(stride)) +
                                               static_cast<std::size_t>(width));
}

std::size_t IndexedSurface::offset(std::int32_t x, std::int32_t y) const {
    assert(x >= 0 && x < width_ && y >= 0 && y < height_);
    return (static_cast<std::size_t>(y) * static_cast<std::size_t>(stride_)) + static_cast<std::size_t>(x);
}

std::uint8_t IndexedSurface::at(std::int32_t x, std::int32_t y) const { return pixels_[offset(x, y)]; }

void IndexedSurface::put_pixel(std::int32_t x, std::int32_t y, std::int32_t colour) {
    if (x < clip_.left || x >= clip_.right || y < clip_.top || y >= clip_.bottom) {
        return;
    }

    pixels_[offset(x, y)] = static_cast<std::uint8_t>(colour);
}

void IndexedSurface::recolour(const std::array<std::uint8_t, 256>& table) {
    std::ranges::transform(pixels_, pixels_.begin(), [&](std::uint8_t pixel) { return table[pixel]; });
}

std::span<std::uint8_t> IndexedSurface::row(std::int32_t x, std::int32_t y, std::int32_t count) {
    assert(count >= 0 && x + count <= width_);
    return pixels_.subspan(offset(x, y), static_cast<std::size_t>(count));
}

void IndexedSurface::fill_run(std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t colour) {
    if (width == 0) {
        return;
    }

    const std::size_t start = offset(x, y);
    assert(x + width <= width_);
    std::fill_n(pixels_.begin() + static_cast<std::ptrdiff_t>(start), width, static_cast<std::uint8_t>(colour));
}

}  // namespace wh::renderer
