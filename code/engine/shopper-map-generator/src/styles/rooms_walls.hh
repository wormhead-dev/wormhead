// SPDX-License-Identifier: GPL-3.0-or-later
// The walls of a Rooms map, with the cells and solid blocks that stand on its
// frame.
#pragma once

#include <drawing/canvas.hh>
#include <styles/rooms_grid.hh>
#include <styles/rooms_taste.hh>

#include <wh/math/random_source.hh>

#include <cstdint>
#include <vector>

namespace wh::shopper_map_generator {

// A straight stretch of a wall between two crossings.
struct Bar {
    bool upright = false;
    std::int32_t at = 0;    // the middle of its thickness
    std::int32_t from = 0;  // along its length
    std::int32_t to = 0;
    std::int32_t thick = 0;
};

class RoomsWalls {
public:
    // Everything it is given outlives it.
    RoomsWalls(math::RandomSource& random, Canvas& canvas, RoomsGrid& grid, const RoomsTaste& taste)
        : random_(random)
        , canvas_(canvas)
        , grid_(grid)
        , taste_(taste)
        , thick_(taste.thick) {}

    void build();

    [[nodiscard]] const std::vector<Bar>& bars() const { return bars_; }

    // How thick the last wall is: they differ on a map of mixed ones.
    [[nodiscard]] std::int32_t thick() const { return thick_; }

private:
    struct PlanShape;

    [[nodiscard]] static PlanShape shape_of(RoomsPlan plan);

    // A long wall round the large room, open on the far side.
    void build_great_hall();
    // Small rooms on the roof or the floor, shut but for one door.
    void build_cells();
    // Solid blocks grown out of the frame, with a notch to hide in.
    void build_masses();

    // Walls only ever touch at the end they grow from, so no room is shut in.
    void grow_walls();
    [[nodiscard]] WallPath try_wall(const PlanShape& shape);
    // Whether the frame goes on for a while to both sides of the crossing.
    [[nodiscard]] bool is_held(Node node) const;
    void take_path(const WallPath& path);
    void draw_path(const WallPath& path);
    void draw_bar(const Bar& bar);

    math::RandomSource& random_;
    Canvas& canvas_;
    RoomsGrid& grid_;
    const RoomsTaste& taste_;
    std::int32_t thick_;
    std::vector<Bar> bars_;
};

}  // namespace wh::shopper_map_generator
