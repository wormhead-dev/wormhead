// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::IndexedSurface -- an 8-bit picture of palette indices with a
// clip rectangle, the shape of the picture the game draws on.
#pragma once

#include <wh/renderer/raster/image_view.hh>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace wh::renderer {

// A half-open rectangle in whole pixels: left <= x < right, top <= y < bottom.
struct ClipRect {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;

    friend constexpr bool operator==(const ClipRect&, const ClipRect&) = default;
};

class IndexedSurface {
public:
    // A surface of `width` by `height` pixels, all index 0, clipped to itself.
    IndexedSurface(std::int32_t width, std::int32_t height);

    // A surface on pixels the caller owns and keeps alive, rows `stride`
    // bytes apart (at least `width`), clipped to itself: a game's own back
    // buffer, which its other code draws on too.
    IndexedSurface(std::int32_t width, std::int32_t height, std::int32_t stride, std::span<std::uint8_t> pixels);

    IndexedSurface(const IndexedSurface&) = delete;
    IndexedSurface& operator=(const IndexedSurface&) = delete;
    IndexedSurface(IndexedSurface&&) noexcept = default;
    IndexedSurface& operator=(IndexedSurface&&) noexcept = default;
    ~IndexedSurface() = default;

    [[nodiscard]] std::int32_t width() const { return width_; }

    [[nodiscard]] std::int32_t height() const { return height_; }

    [[nodiscard]] std::int32_t stride() const { return stride_; }

    // Every byte, rows stride apart.
    [[nodiscard]] std::span<const std::uint8_t> pixels() const { return pixels_; }

    // The same bytes to write, for a writer that keeps to the surface itself
    // and ignores the clip.
    [[nodiscard]] std::span<std::uint8_t> bytes() { return pixels_; }

    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const;

    [[nodiscard]] const ClipRect& clip() const { return clip_; }

    void set_clip(const ClipRect& clip) { clip_ = clip; }

    // The pixel takes the colour's low byte when it lies inside the clip
    // rectangle.
    void put_pixel(std::int32_t x, std::int32_t y, std::int32_t colour);

    // The surface as a picture to blit from.
    [[nodiscard]] ImageView view() const {
        return {.width = width_, .height = height_, .stride = stride_, .pixels = pixels_};
    }

    // Every byte of the whole buffer through `table`.
    void recolour(const std::array<std::uint8_t, 256>& table);

    // One row's run of `width` pixels from (x, y) set to the colour's low byte,
    // unclipped: the caller has clipped it (the fill's memset).
    void fill_run(std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t colour);

    // The `count` pixels of row y from x on, for a caller that has clipped
    // them: the blitters' whole-row writes.
    [[nodiscard]] std::span<std::uint8_t> row(std::int32_t x, std::int32_t y, std::int32_t count);

private:
    [[nodiscard]] std::size_t offset(std::int32_t x, std::int32_t y) const;

    std::int32_t width_;
    std::int32_t height_;
    std::int32_t stride_;
    std::vector<std::uint8_t> owned_;  // empty when the caller owns the pixels
    std::span<std::uint8_t> pixels_;
    ClipRect clip_;
};

}  // namespace wh::renderer
