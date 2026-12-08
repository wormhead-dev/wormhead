// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::ImageView -- an 8-bit picture of palette indices the blitters
// read from: a sprite frame, a text image, a sky strip. Rows are `stride`
// bytes apart. WA.exe's blitters address a pixel as row * stride + column
// with no check, so a column past the row's end reads the next row; only a
// pixel outside the picture's bytes is out of reach.
#pragma once

#include <wh/assets/pictures/image.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::renderer {

struct ImageView {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::int32_t stride = 0;
    std::span<const std::uint8_t> pixels;

    // The byte at row * stride + column, or nothing outside the picture's bytes.
    [[nodiscard]] std::optional<std::uint8_t> at(std::int32_t x, std::int32_t y) const {
        const std::int64_t offset = (static_cast<std::int64_t>(y) * stride) + x;
        if (offset < 0 || offset >= static_cast<std::int64_t>(pixels.size())) {
            return std::nullopt;
        }

        return pixels[static_cast<std::size_t>(offset)];
    }

    // The `count` bytes from row * stride + column on, or nothing when any of
    // them lies outside the picture's bytes: the blitters' whole-row path,
    // which a row that leaves the bytes takes pixel by pixel instead.
    [[nodiscard]] std::optional<std::span<const std::uint8_t>> row(std::int32_t x, std::int32_t y,
                                                                   std::int32_t count) const {
        const std::int64_t first = (static_cast<std::int64_t>(y) * stride) + x;
        if (count < 0 || first < 0 || first + count > static_cast<std::int64_t>(pixels.size())) {
            return std::nullopt;
        }

        return pixels.subspan(static_cast<std::size_t>(first), static_cast<std::size_t>(count));
    }
};

// A loaded picture's rows as the blitters read them.
[[nodiscard]] inline ImageView view_of(const assets::Image& image) {
    return {.width = image.width,
            .height = image.height,
            .stride = static_cast<std::int32_t>(image.stride),
            .pixels = std::span<const std::uint8_t>(image.pixels).first(image.stride * image.height)};
}

}  // namespace wh::renderer
