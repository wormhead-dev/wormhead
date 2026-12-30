// SPDX-License-Identifier: GPL-3.0-or-later
// A Platforms map while it is drawn: its frame and ground, and the level
// stretches things are stood on and hung from.
#pragma once

#include <drawing/canvas.hh>

#include <wh/math/random_source.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::shopper_map_generator {

// Most lengths are whole tiles.
inline constexpr std::int32_t TILE = 16;

// The nearest whole number of tiles.
[[nodiscard]] constexpr std::int32_t on_tiles(std::int32_t length) { return (length + TILE / 2) / TILE * TILE; }

// A level stretch of land: a top to stand things on, an underside to hang
// them from, or the ground.
struct Surface {
    std::int32_t y = 0;
    std::int32_t left = 0;
    std::int32_t right = 0;
};

class PlatformsLand {
public:
    // Draws the frame and the ground, and keeps some air open.
    explicit PlatformsLand(math::RandomSource& random);

    [[nodiscard]] Canvas& canvas() { return canvas_; }

    // How thick the side walls and the roof are.
    [[nodiscard]] std::int32_t side() const { return side_; }

    [[nodiscard]] std::int32_t roof() const { return roof_; }

    // The ground's lowest row; most of the ground is higher.
    [[nodiscard]] std::int32_t floor() const { return floor_; }

    // The ground's height below a stretch, or nothing over a hole.
    [[nodiscard]] std::optional<std::int32_t> ground_at(std::int32_t left, std::int32_t right) const;

    void add_top(std::int32_t y, std::int32_t left, std::int32_t right) { tops_.push_back({y, left, right}); }

    void add_underside(std::int32_t y, std::int32_t left, std::int32_t right) {
        undersides_.push_back({y, left, right});
    }

    [[nodiscard]] const std::vector<Surface>& tops() const { return tops_; }

    [[nodiscard]] const std::vector<Surface>& undersides() const { return undersides_; }

private:
    void draw_walls(math::RandomSource& random);
    void draw_roof(math::RandomSource& random);
    // Ground in steps of one tile, with the holes real maps have.
    void draw_ground(math::RandomSource& random);
    // One wide stretch of air to swing in, which no shelf or big piece enters.
    void keep_air_open(math::RandomSource& random);

    Canvas canvas_;
    std::int32_t side_ = 0;
    std::int32_t roof_ = 0;
    std::int32_t floor_ = 0;
    std::vector<Surface> ground_;
    std::vector<Surface> tops_;
    std::vector<Surface> undersides_;
};

}  // namespace wh::shopper_map_generator
