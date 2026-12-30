// SPDX-License-Identifier: GPL-3.0-or-later
// A picture of yes and no, a byte per pixel.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace wh::shopper_map_generator {

class Mask {
public:
    Mask(std::int32_t width, std::int32_t height)
        : width_(width)
        , height_(height)
        , cells_(static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) {}

    [[nodiscard]] std::int32_t width() const { return width_; }

    [[nodiscard]] std::int32_t height() const { return height_; }

    [[nodiscard]] bool at(std::int32_t x, std::int32_t y) const { return cells_[index(x, y)] != 0; }

    void set(std::int32_t x, std::int32_t y, bool value = true) {
        cells_[index(x, y)] = static_cast<std::uint8_t>(value ? 1 : 0);
    }

    // The columns from `left` up to `right` of a row, `right` left out.
    [[nodiscard]] std::span<std::uint8_t> span(std::int32_t y, std::int32_t left, std::int32_t right) {
        return std::span(cells_).subspan(index(left, y), static_cast<std::size_t>(right - left));
    }

    [[nodiscard]] std::span<const std::uint8_t> span(std::int32_t y, std::int32_t left, std::int32_t right) const {
        return std::span(cells_).subspan(index(left, y), static_cast<std::size_t>(right - left));
    }

    [[nodiscard]] const std::vector<std::uint8_t>& cells() const { return cells_; }

private:
    [[nodiscard]] std::size_t index(std::int32_t x, std::int32_t y) const {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x);
    }

    std::int32_t width_;
    std::int32_t height_;
    std::vector<std::uint8_t> cells_;
};

}  // namespace wh::shopper_map_generator
