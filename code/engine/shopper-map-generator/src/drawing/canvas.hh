// SPDX-License-Identifier: GPL-3.0-or-later
// The land while it is drawn. Boxes are given by two opposite corners in any
// order, the right and bottom ones left out; what lies off the map is not
// drawn. All coordinates are whole pixels.
#pragma once

#include <drawing/mask.hh>

#include <wh/shopper_map_generator/land_picture.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::shopper_map_generator {

inline constexpr std::int32_t MAP_WIDTH = LandPicture::WIDTH;
inline constexpr std::int32_t MAP_HEIGHT = LandPicture::HEIGHT;

// The least free space left round a new piece: enough for a worm on a rope.
inline constexpr std::int32_t WALK = 44;

enum class Paint : std::uint8_t {
    AIR,
    LAND,
};

struct Point {
    std::int32_t x = 0;
    std::int32_t y = 0;
};

struct Box {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;
};

class Canvas {
public:
    Canvas();
    explicit Canvas(Mask land);

    void rect(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1, Paint paint = Paint::LAND);
    // Every pixel the shape touches, its outline included.
    void polygon(const std::vector<Point>& points, Paint paint = Paint::LAND);
    void disc(std::int32_t x, std::int32_t y, std::int32_t radius);

    // Whether the box is on the map, clear of the open air kept free, and has
    // no land in it.
    [[nodiscard]] bool is_free(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) const;
    // Whether the box is on the map and all land.
    [[nodiscard]] bool is_filled(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) const;
    // The first row from `top` down with land between two columns.
    [[nodiscard]] std::optional<std::int32_t> land_below(std::int32_t left, std::int32_t right, std::int32_t top) const;

    // A box is_free answers no for, or none.
    void keep_open(std::optional<Box> open_air) { open_air_ = open_air; }

    [[nodiscard]] const Mask& land() const { return land_; }

private:
    Mask land_;
    std::optional<Box> open_air_;
};

}  // namespace wh::shopper_map_generator
