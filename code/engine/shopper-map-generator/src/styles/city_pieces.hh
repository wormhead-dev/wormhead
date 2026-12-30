// SPDX-License-Identifier: GPL-3.0-or-later
// The buildings of a city and what grows from them: balconies and rooms on
// their walls, masts and tanks on their roofs, things in the streets between
// them and fittings on the frame. Nothing is placed loose in the air, and
// every piece keeps a worm's way round it. A City map is made of these, and
// each half of a Fly map uses them too.
#pragma once

#include <drawing/canvas.hh>
#include <drawing/openings.hh>
#include <drawing/weighted.hh>
#include <measures/land_regions.hh>

#include <wh/math/random_source.hh>

#include <cstdint>
#include <vector>

namespace wh::shopper_map_generator {

// What grows from an outside wall.
enum class SidePiece : std::uint8_t {
    NONE,
    BALCONY,
    ALCOVE,
    BOX,
    SIGN,
    SHELF,
    AWNING,
    PIPES,
};

// What stands on a roof.
enum class RoofPiece : std::uint8_t {
    NONE,
    MAST,
    DISH,
    TANK,
    HUT,
    BOARD,
    CRANE,
    VENTS,
};

enum class BuildingPlan : std::uint8_t {
    STEPPED,
    OVERHANG,
    TOWER,
    GATE,
    SPLIT,
    HOUSE,
    TERRACE,
    FACTORY,
};

// Which side wall of the map a building leans on.
enum class LeansOn : std::uint8_t {
    NOTHING,
    LEFT_WALL,
    RIGHT_WALL,
};

struct BuildingSite {
    std::int32_t left = 0;
    std::int32_t right = 0;
    std::int32_t height = 0;
    LeansOn leans_on = LeansOn::NOTHING;
};

struct Building {
    std::int32_t left = 0;
    std::int32_t right = 0;
    std::int32_t top = 0;
    std::vector<Box> tiers;
};

// The inner edges of the frame the city stands in.
struct CityFrame {
    std::int32_t left = 0;
    std::int32_t right = 0;
    std::int32_t roof = 0;
    std::int32_t floor = 0;
};

class CityPieces {
public:
    // Draws the city's own taste: how its edges look and what it favours.
    CityPieces(math::RandomSource& random, Canvas& canvas);

    void set_frame(const CityFrame& frame) { frame_ = frame; }

    [[nodiscard]] const WeightedTable<SidePiece>& side_pieces() const { return side_pieces_; }

    [[nodiscard]] const std::vector<Building>& buildings() const { return buildings_; }

    // A building on the floor with everything on it.
    void add_building(BuildingPlan plan, const BuildingSite& site);
    // Things on the ground between buildings, and holes in it.
    void furnish_streets(std::vector<Stretch> streets);
    void hang_from_roof();
    // Pieces down a side wall from `from`, a gap between them. `side` points
    // into the map: 1 on the left wall and -1 on the right one.
    void grow_from_wall(std::int32_t side, std::int32_t from, Stretch gap);
    // One piece on an outside wall at height y. `side` points away from the wall.
    bool add_side_piece(SidePiece piece, std::int32_t side, std::int32_t wall, std::int32_t y);
    // Small things along a shelf.
    void furnish_shelf(std::int32_t y, std::int32_t left, std::int32_t right);

private:
    enum class Edge : std::uint8_t {
        PLAIN,
        BRICK,
        RIBS
    };
    enum class Corner : std::uint8_t {
        SQUARE,
        CUT,
        MIXED
    };
    enum class Corners : std::uint8_t {
        AS_THE_CITY,
        SQUARE
    };
    enum class RoofHanging : std::uint8_t {
        BLOCK,
        HANGER,
        HOOK,
        SWING,
        HOUSE
    };
    enum class WallPiece : std::uint8_t {
        BLOCK,
        CAVE,
        SHELF,
        STEPS
    };
    enum class StreetPiece : std::uint8_t {
        STATUE,
        CRATES,
        KIOSK,
        LAMP,
        TRUCK,
        MOUND,
        STAIR
    };

    // The plans. Each draws its tiers and adds them to the building.
    void add_tier(Building& building, const Box& tier, Corners corners = Corners::AS_THE_CITY);
    void draw_stepped(Building& building);
    void draw_overhang(Building& building, LeansOn leans_on);
    void draw_tower(Building& building);
    void draw_gate(Building& building, LeansOn leans_on);
    void draw_split(Building& building);
    void draw_terrace(Building& building, LeansOn leans_on);
    void draw_factory(Building& building);
    void draw_house(Building& building);
    void draw_plan(BuildingPlan plan, Building& building, LeansOn leans_on);
    // A narrow way right through a building, straight or on a slant.
    void cut_alley(std::int32_t at, const Building& building);

    void texture_walls(const Building& building);
    void add_ribs_or_bricks(const Box& tier, std::int32_t y);
    // Rooms with a door in an outside wall: places to hide from the rope.
    void hollow_rooms(const Building& building);
    // Windows with a cross in them, so that no worm can end up shut inside.
    void cut_windows(const Building& building);
    void add_side_pieces(const Building& building);
    void add_roof_pieces(const Building& building);

    // Each draws one piece and returns the width or height it took, 0 when
    // there was no room.
    std::int32_t add_roof_piece(RoofPiece piece, std::int32_t x, std::int32_t y, std::int32_t limit);
    std::int32_t add_crane(std::int32_t x, std::int32_t y, std::int32_t limit);
    std::int32_t add_street_piece(StreetPiece piece, std::int32_t x, std::int32_t limit);
    std::int32_t add_roof_hanging(RoofHanging piece, std::int32_t x);
    std::int32_t add_wall_piece(WallPiece piece, std::int32_t side, std::int32_t wall, std::int32_t y);

    // How far a building's walls go into the ground, so that they stand on it.
    [[nodiscard]] std::int32_t base() const { return frame_.floor + 2; }

    [[nodiscard]] bool has_roof_room(std::int32_t x, std::int32_t y, std::int32_t limit, BoxSize size) const;

    math::RandomSource& random_;
    Canvas& canvas_;
    CityFrame frame_;
    Edge edge_;
    Corner corner_;
    std::int32_t window_size_;
    WeightedTable<SidePiece> side_pieces_;
    WeightedTable<RoofPiece> roof_pieces_;
    WeightedTable<RoofHanging> roof_hangings_;
    WeightedTable<WallPiece> wall_pieces_;
    std::vector<Building> buildings_;
};

}  // namespace wh::shopper_map_generator
