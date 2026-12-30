// SPDX-License-Identifier: GPL-3.0-or-later
// The left half of a Fly map, up to the pillar: a corner under the roof, the
// side wall, the ground and the open air. The right half is one of these too,
// turned over.
#pragma once

#include <drawing/canvas.hh>
#include <drawing/mask.hh>
#include <drawing/openings.hh>
#include <styles/city_pieces.hh>

#include <wh/math/random_source.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::shopper_map_generator {

// Something small and loose in the open air, to start the flight from.
enum class FlyAnchor : std::uint8_t {
    BALL,
    TILE,
    DIAMOND,
    CROSS,
    CUP,
    BOWL,
};

// What both halves of a map have in common.
struct FlyPlan {
    std::int32_t floor = 0;
    std::int32_t side = 0;  // how thick the side wall is
    std::int32_t top = 0;   // the pillar's
    std::optional<FlyAnchor> anchor;
    Point anchor_at;
};

class FlyHalf {
public:
    // The pillar is a map of its own and outlives the half.
    FlyHalf(math::RandomSource& random, const FlyPlan& plan, const Mask& pillar);

    FlyHalf(const FlyHalf&) = delete;
    FlyHalf& operator=(const FlyHalf&) = delete;

    // Only what is left of the middle is the half's.
    [[nodiscard]] const Mask& draw();

private:
    void draw_frame();

    // What hangs in the corner under the roof.
    void draw_corner();
    // A roof that turns down at its end, with things to stand on inside.
    void draw_corner_arm();
    // A heavy block with cut edges and rooms in it.
    void draw_corner_block();
    // A thick roof and a long shelf below it that bends back to the wall.
    void draw_corner_hall();
    // Something hanging in the air.
    void draw_corner_float();
    void add_long_shelf();

    // What stands on the ground between the side wall and the pillar.
    void draw_ground();
    // Each returns where the open ground beside the pillar begins.
    std::int32_t draw_stairs();
    std::int32_t draw_town(std::int32_t end);
    std::int32_t draw_grove();
    std::int32_t draw_hill(std::int32_t end);
    void draw_tree(std::int32_t at, std::int32_t half, std::int32_t layers, std::int32_t trunk);
    // A second, lower tower between the wall and the pillar.
    void add_stand();
    void add_anchor(FlyAnchor anchor);
    void draw_anchor(FlyAnchor anchor, Point at);
    void draw_tile(Point at);
    void draw_diamond(Point at);
    void draw_cross(Point at);
    // A small walk with a back to it.
    void draw_bowl(Point at);

    // Balconies and rooms on the pillar's side.
    void add_pillar_ledges();
    // Where the pillar's left side is in a row.
    [[nodiscard]] std::int32_t pillar_edge(std::int32_t y) const;

    math::RandomSource& random_;
    const Mask& pillar_;
    FlyPlan plan_;
    Canvas canvas_;
    CityPieces pieces_;
    std::int32_t foot_ = 0;        // the pillar's first column near the ground
    std::int32_t corner_low_ = 0;  // the row the side wall is clear from
    std::vector<Stretch> streets_;
};

}  // namespace wh::shopper_map_generator
