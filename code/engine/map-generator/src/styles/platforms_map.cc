// SPDX-License-Identifier: GPL-3.0-or-later
// Draws a Platforms map. It gets one theme, which decides what it favours.
// The big pieces go in first, then the shelves fill the levels between them,
// then things are stood on every shelf and hung under it. The numbers in the
// drawing functions are the pieces' own shapes and the spread of their
// sizes, in pixels.
#include <styles/platforms_map.hh>

#include <drawing/canvas.hh>
#include <drawing/openings.hh>
#include <drawing/weighted.hh>
#include <measures/land_regions.hh>

#include <wh/math/random_source.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace wh::map_generator {

namespace {

constexpr std::int32_t TILE = 16;

// The nearest whole number of tiles.
constexpr std::int32_t on_tiles(std::int32_t length) { return (length + TILE / 2) / TILE * TILE; }

enum class BigPiece : std::uint8_t {
    CROOK,    // a thick walk with one or two bends
    SLAB,     // a heavy block with a stepped skyline and rooms in it
    PYRAMID,  // stairs up from the ground
    HULL,     // an airship
    HILL,     // a block on the ground
    TOWER,    // a column with shelves on both sides
    TREE,
    RAMP,     // a slanting girder between two flat ends
    MACHINE,  // a box with an arm, on one leg or hanger
    KEEP,     // a castle block with a room inside
};

enum class ShelfKind : std::uint8_t {
    FLAT,
    STAIRS,
    CLUMP,
    ROOM,
    TEETH,
    BELT,
    SLOPE
};
enum class TopPiece : std::uint8_t {
    PIPE,
    BLOCK,
    BUSH,
    POST,
    STACK,
    TABLE,
    HUT
};
enum class UnderPiece : std::uint8_t {
    NONE,
    LUMP,
    LAMP,
    SPIKES,
    BAR
};
enum class WallPiece : std::uint8_t {
    NONE,
    SHELF,
    BLOCK,
    BOX
};
enum class CrookStart : std::uint8_t {
    WALL,
    ROOF,
    GROUND
};
enum class RoofKind : std::uint8_t {
    WHOLE,
    DASHED,
    STEPPED
};
enum class Theme : std::uint8_t {
    ARCADE,
    CASTLE,
    FACTORY,
    FLEET,
    WAREHOUSE
};

struct Taste {
    WeightedTable<BigPiece> big_pieces;
    WeightedTable<ShelfKind> shelves;
    WeightedTable<TopPiece> tops;
    WeightedTable<UnderPiece> unders;
    Stretch tile_rows;  // how many rows of loose tiles
};

Taste taste_of(Theme theme) {
    switch (theme) {
    case Theme::ARCADE:
        return {.big_pieces = {{BigPiece::CROOK, 7},
                               {BigPiece::SLAB, 4},
                               {BigPiece::PYRAMID, 2},
                               {BigPiece::HULL, 2},
                               {BigPiece::HILL, 3},
                               {BigPiece::TOWER, 1},
                               {BigPiece::TREE, 2}},
                .shelves = {{ShelfKind::FLAT, 4},
                            {ShelfKind::STAIRS, 4},
                            {ShelfKind::CLUMP, 4},
                            {ShelfKind::ROOM, 2},
                            {ShelfKind::TEETH, 1}},
                .tops = {{TopPiece::PIPE, 5},
                         {TopPiece::BLOCK, 4},
                         {TopPiece::BUSH, 3},
                         {TopPiece::POST, 1},
                         {TopPiece::STACK, 3},
                         {TopPiece::TABLE, 1}},
                .unders = {{UnderPiece::LUMP, 4},
                           {UnderPiece::LAMP, 2},
                           {UnderPiece::SPIKES, 1},
                           {UnderPiece::BAR, 2},
                           {UnderPiece::NONE, 2}},
                .tile_rows = {1, 3}};
    case Theme::CASTLE:
        return {.big_pieces = {{BigPiece::KEEP, 5},
                               {BigPiece::CROOK, 5},
                               {BigPiece::SLAB, 3},
                               {BigPiece::TOWER, 2},
                               {BigPiece::PYRAMID, 1}},
                .shelves = {{ShelfKind::TEETH, 5},
                            {ShelfKind::FLAT, 3},
                            {ShelfKind::STAIRS, 3},
                            {ShelfKind::ROOM, 3},
                            {ShelfKind::CLUMP, 1}},
                .tops = {{TopPiece::BLOCK, 4},
                         {TopPiece::POST, 2},
                         {TopPiece::STACK, 3},
                         {TopPiece::HUT, 3},
                         {TopPiece::BUSH, 1}},
                .unders = {{UnderPiece::SPIKES, 5},
                           {UnderPiece::LUMP, 3},
                           {UnderPiece::LAMP, 3},
                           {UnderPiece::BAR, 1},
                           {UnderPiece::NONE, 1}},
                .tile_rows = {0, 1}};
    case Theme::FACTORY:
        return {.big_pieces = {{BigPiece::CROOK, 4},
                               {BigPiece::RAMP, 5},
                               {BigPiece::TOWER, 4},
                               {BigPiece::MACHINE, 4},
                               {BigPiece::SLAB, 2}},
                .shelves = {{ShelfKind::BELT, 5}, {ShelfKind::SLOPE, 5}, {ShelfKind::FLAT, 3}, {ShelfKind::ROOM, 1}},
                .tops = {{TopPiece::BLOCK, 5},
                         {TopPiece::STACK, 4},
                         {TopPiece::POST, 2},
                         {TopPiece::PIPE, 3},
                         {TopPiece::HUT, 2},
                         {TopPiece::TABLE, 1}},
                .unders = {{UnderPiece::LAMP, 4}, {UnderPiece::BAR, 4}, {UnderPiece::LUMP, 1}, {UnderPiece::NONE, 2}},
                .tile_rows = {0, 1}};
    case Theme::FLEET:
        return {.big_pieces = {{BigPiece::HULL, 9}, {BigPiece::CROOK, 3}, {BigPiece::TOWER, 1}},
                .shelves = {{ShelfKind::CLUMP, 5}, {ShelfKind::FLAT, 3}, {ShelfKind::STAIRS, 2}, {ShelfKind::ROOM, 1}},
                .tops = {{TopPiece::POST, 2},
                         {TopPiece::BLOCK, 5},
                         {TopPiece::STACK, 4},
                         {TopPiece::BUSH, 1},
                         {TopPiece::HUT, 3},
                         {TopPiece::TABLE, 1}},
                .unders = {{UnderPiece::LAMP, 3}, {UnderPiece::LUMP, 4}, {UnderPiece::BAR, 2}, {UnderPiece::NONE, 2}},
                .tile_rows = {0, 2}};
    default:  // Theme::WAREHOUSE
        break;
    }

    return {.big_pieces = {{BigPiece::SLAB, 6}, {BigPiece::CROOK, 6}, {BigPiece::MACHINE, 2}, {BigPiece::PYRAMID, 2}},
            .shelves = {{ShelfKind::FLAT, 7}, {ShelfKind::ROOM, 4}, {ShelfKind::SLOPE, 2}, {ShelfKind::STAIRS, 1}},
            .tops = {{TopPiece::STACK, 6},
                     {TopPiece::BLOCK, 5},
                     {TopPiece::HUT, 3},
                     {TopPiece::TABLE, 1},
                     {TopPiece::POST, 1}},
            .unders = {{UnderPiece::BAR, 4}, {UnderPiece::LAMP, 3}, {UnderPiece::LUMP, 2}, {UnderPiece::NONE, 2}},
            .tile_rows = {0, 0}};
}

// A level stretch of land: a top to stand things on, an underside to hang
// them from, or the ground.
struct Surface {
    std::int32_t y = 0;
    std::int32_t left = 0;
    std::int32_t right = 0;
};

// One straight stretch of a crook.
struct Leg {
    Box box;
    Point heading;
};

// A shelf being drawn, and the parts of it left for fittings.
struct Shelf {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t length = 0;
    Stretch top;
    Stretch underside;
};

class PlatformsMap {
public:
    explicit PlatformsMap(math::RandomSource random);

    Mask draw() {
        draw_walls();
        draw_roof();
        draw_ground();
        keep_air_open();
        add_big_pieces();
        fill_levels();
        grow_from_walls();
        hold_up_shelves();
        canvas_.keep_open(std::nullopt);
        add_fittings();
        add_tile_rows();
        return canvas_.land();
    }

private:
    void draw_walls();
    void draw_roof();
    // Ground in steps of one tile, with the holes real maps have.
    void draw_ground();
    // One wide stretch of air to swing in, which no shelf or big piece enters.
    void keep_air_open();
    // The ground's height below a stretch, or nothing over a hole.
    [[nodiscard]] std::optional<std::int32_t> ground_at(std::int32_t left, std::int32_t right) const;

    // Each returns whether there was room for it.
    void add_big_pieces();
    [[nodiscard]] bool add_big_piece(BigPiece piece);
    [[nodiscard]] bool add_crook();
    [[nodiscard]] std::optional<Point> start_crook(CrookStart start, std::int32_t thick, Point& heading);
    [[nodiscard]] std::vector<Leg> lay_crook(CrookStart start, std::int32_t thick, Point at, Point heading);
    void add_grips(const Box& wall);
    [[nodiscard]] bool add_slab();
    [[nodiscard]] bool add_ramp();
    [[nodiscard]] bool add_pyramid();
    [[nodiscard]] bool add_hill();
    [[nodiscard]] bool add_tower();
    [[nodiscard]] bool add_tree();
    [[nodiscard]] bool add_hull();
    [[nodiscard]] bool add_keep();
    [[nodiscard]] bool add_machine();

    void fill_levels();
    // One shelf with its top at y. It keeps a worm's way round it, except at
    // the walls.
    [[nodiscard]] bool add_shelf(ShelfKind kind, std::int32_t x, std::int32_t y, std::int32_t length);
    [[nodiscard]] bool has_shelf_room(ShelfKind kind, const Shelf& shelf) const;
    void shape_shelf(ShelfKind kind, Shelf& shelf);
    void shape_stairs(Shelf& shelf);
    void shape_slope(Shelf& shelf);
    void shape_clump(Shelf& shelf);
    void shape_room(Shelf& shelf);
    void grow_from_walls();
    void draw_wall_piece(WallPiece piece, std::int32_t side, std::int32_t wall, const Surface& at, std::int32_t tall);
    // Some shelves stand on a post or hang from the one above.
    void hold_up_shelves();

    void add_fittings();
    // Each returns the width it took, 0 when there was no room.
    [[nodiscard]] std::int32_t stand_piece(TopPiece piece, std::int32_t x, std::int32_t y, std::int32_t limit);
    [[nodiscard]] std::int32_t hang_piece(UnderPiece piece, std::int32_t x, std::int32_t y, std::int32_t limit);
    // Rows of loose tiles in the open, as platform games have them.
    void add_tile_rows();

    void add_top(std::int32_t y, std::int32_t left, std::int32_t right) { tops_.push_back({y, left, right}); }

    void add_underside(std::int32_t y, std::int32_t left, std::int32_t right) {
        undersides_.push_back({y, left, right});
    }

    math::RandomSource random_;
    Canvas canvas_;
    WeightedTable<BigPiece> big_pieces_;
    WeightedTable<ShelfKind> shelves_;
    WeightedTable<TopPiece> top_pieces_;
    WeightedTable<UnderPiece> under_pieces_;
    std::int32_t tile_rows_;
    std::int32_t thick_;  // of a shelf
    bool capped_;         // shelves end in a slightly thicker cap
    std::int32_t side_ = 0;  // how thick the side walls are
    std::int32_t roof_ = 0;
    std::int32_t floor_ = 0;
    std::vector<Surface> ground_;
    std::vector<Surface> tops_;
    std::vector<Surface> undersides_;
};

PlatformsMap::PlatformsMap(math::RandomSource random) : random_(random) {
    const Taste taste =
        taste_of(random_.pick({Theme::ARCADE, Theme::CASTLE, Theme::FACTORY, Theme::FLEET, Theme::WAREHOUSE}));
    big_pieces_ = varied(random_, taste.big_pieces);
    shelves_ = varied(random_, taste.shelves);
    top_pieces_ = varied(random_, taste.tops);
    under_pieces_ = varied(random_, taste.unders, std::optional(UnderPiece::NONE));
    tile_rows_ = random_.between(taste.tile_rows.from, taste.tile_rows.to);
    thick_ = random_.pick({16, 20, 24, 28});
    capped_ = random_.chance(40);
}

void PlatformsMap::draw_walls() {
    side_ = random_.pick({12, 16, 20});
    roof_ = random_.pick({12, 16, 20});
    canvas_.rect(0, 0, side_, MAP_HEIGHT);
    canvas_.rect(MAP_WIDTH - side_, 0, MAP_WIDTH, MAP_HEIGHT);

    for (const std::int32_t x : {0, MAP_WIDTH - side_}) {
        const std::int32_t gaps = random_.pick({0, 1, 1, 2, 2});

        for (const Stretch& gap : gaps_in(random_, {120, MAP_HEIGHT - 90}, {gaps, 40, 72, 60})) {
            canvas_.rect(x, gap.from, x + side_, gap.to, Paint::AIR);
        }
    }
}

void PlatformsMap::draw_roof() {
    const RoofKind kind =
        pick_weighted<RoofKind>(random_, {{RoofKind::WHOLE, 4}, {RoofKind::DASHED, 4}, {RoofKind::STEPPED, 3}});
    canvas_.rect(0, 0, MAP_WIDTH, roof_);

    if (kind == RoofKind::DASHED) {
        std::int32_t x = random_.between(90, 180);

        while (x < MAP_WIDTH - 150) {
            const std::int32_t gap = random_.between(28, 60);
            canvas_.rect(x, 0, x + gap, roof_, Paint::AIR);
            x += gap + on_tiles(random_.between(60, 230));
        }
    } else {
        const std::int32_t gaps = random_.pick({0, 1, 2, 3});

        for (const Stretch& gap : gaps_in(random_, {0, MAP_WIDTH}, {gaps, 46, 90, 150})) {
            canvas_.rect(gap.from, 0, gap.to, roof_, Paint::AIR);
        }
    }

    if (kind == RoofKind::STEPPED) {  // lower in places
        std::int32_t x = random_.between(0, 200);

        while (x < MAP_WIDTH - 120) {
            const std::int32_t wide = on_tiles(random_.between(90, 230));
            const std::int32_t drop = on_tiles(random_.between(16, 60));
            const std::int32_t right = std::min(MAP_WIDTH, x + wide);

            if (canvas_.is_filled(x, 1, right, roof_ - 1)) {
                canvas_.rect(x, 0, right, roof_ + drop);
                add_underside(roof_ + drop, x, right);
            }

            x += wide + random_.between(130, 330);
        }
    }

    add_underside(roof_, side_, MAP_WIDTH - side_);
}

void PlatformsMap::draw_ground() {
    constexpr std::int32_t TRIES_PER_HOLE = 3;
    constexpr std::int32_t MOST_HOLES = 3;
    floor_ = MAP_HEIGHT - random_.pick({16, 20, 24});
    canvas_.rect(0, floor_, MAP_WIDTH, MAP_HEIGHT);
    std::int32_t x = 0;

    while (x < MAP_WIDTH) {
        std::int32_t wide = on_tiles(random_.between(110, 330));

        if (MAP_WIDTH - x - wide < 90) {
            wide = MAP_WIDTH - x;
        }

        const std::int32_t top = floor_ - TILE * random_.pick({0, 0, 0, 1, 1, 2, 3, 4});
        canvas_.rect(x, top, x + wide, MAP_HEIGHT);
        ground_.push_back({top, x, x + wide});
        add_top(top, std::max(side_, x), std::min(MAP_WIDTH - side_, x + wide));
        x += wide;
    }

    const std::int32_t tries = random_.pick({1, 2, 2, 3}) * TRIES_PER_HOLE;
    std::int32_t holes = 0;

    for (std::int32_t attempt = 0; attempt < tries && holes < MOST_HOLES; ++attempt) {
        const std::int32_t size = floor_hole_width(random_);
        const std::int32_t left = random_.between(140, MAP_WIDTH - 140 - size);

        // Only in the middle of one step, not where two of them meet.
        if (std::ranges::any_of(
                ground_, [&](const Surface& step) { return step.left < left - 30 && left + size + 30 < step.right; })) {
            canvas_.rect(left, floor_ - 5 * TILE, left + size, MAP_HEIGHT, Paint::AIR);
            ++holes;
        }
    }
}

void PlatformsMap::keep_air_open() {
    const std::int32_t wide = random_.between(330, 500);
    const std::int32_t tall = random_.between(170, 230);
    const std::int32_t x = random_.between(side_ + 60, MAP_WIDTH - side_ - 60 - wide);
    const std::int32_t y = random_.between(130, 340);
    canvas_.keep_open(Box{x, y, x + wide, y + tall});
}

std::optional<std::int32_t> PlatformsMap::ground_at(std::int32_t left, std::int32_t right) const {
    if (!canvas_.is_filled(left, MAP_HEIGHT - 6, right, MAP_HEIGHT - 1)) {
        return std::nullopt;
    }

    std::int32_t highest = floor_;

    for (const Surface& step : ground_) {
        if (step.left < right && left < step.right) {
            highest = std::min(highest, step.y);
        }
    }

    return highest;
}

void PlatformsMap::add_big_pieces() {
    constexpr std::int32_t TRIES = 60;
    std::int32_t wanted = random_.pick({4, 5, 5, 6});
    std::map<BigPiece, std::int32_t> added;

    for (std::int32_t attempt = 0; attempt < TRIES && wanted > 0; ++attempt) {
        const BigPiece piece = pick_weighted(random_, big_pieces_);
        std::int32_t most = 2;

        if (piece == BigPiece::HULL) {
            most = 4;
        } else if (piece == BigPiece::CROOK) {
            most = 3;
        }

        if (added[piece] < most && add_big_piece(piece)) {
            ++added[piece];
            --wanted;
        }
    }
}

bool PlatformsMap::add_big_piece(BigPiece piece) {
    switch (piece) {
    case BigPiece::CROOK:
        return add_crook();
    case BigPiece::SLAB:
        return add_slab();
    case BigPiece::PYRAMID:
        return add_pyramid();
    case BigPiece::HULL:
        return add_hull();
    case BigPiece::HILL:
        return add_hill();
    case BigPiece::TOWER:
        return add_tower();
    case BigPiece::TREE:
        return add_tree();
    case BigPiece::RAMP:
        return add_ramp();
    case BigPiece::MACHINE:
        return add_machine();
    default:  // BigPiece::KEEP
        break;
    }

    return add_keep();
}

std::optional<Point> PlatformsMap::start_crook(CrookStart start, std::int32_t thick, Point& heading) {
    if (start == CrookStart::WALL) {
        const std::int32_t side = random_.side();
        const std::int32_t x = side > 0 ? side_ : MAP_WIDTH - side_;
        const std::int32_t y = on_tiles(random_.between(130, floor_ - 170));
        heading = {side, 0};

        if (!canvas_.is_filled(x - side * 2, y - thick, x - side * 8, y + thick)) {
            return std::nullopt;
        }

        return Point{x, y};
    }

    const std::int32_t x = on_tiles(random_.between(230, MAP_WIDTH - 230));

    if (start == CrookStart::ROOF) {
        heading = {0, 1};

        if (!canvas_.is_filled(x - thick, 1, x + thick, roof_ - 1)) {
            return std::nullopt;
        }

        return Point{x, roof_};
    }

    heading = {0, -1};
    return ground_at(x - thick, x + thick).transform([&](std::int32_t y) { return Point{x, y}; });
}

std::vector<Leg> PlatformsMap::lay_crook(CrookStart start, std::int32_t thick, Point at, Point heading) {
    constexpr std::int32_t GAP = 56;
    std::vector<Leg> legs;
    const std::int32_t turn = random_.side();
    const std::int32_t most = random_.pick({2, 2, 3});

    for (std::int32_t number = 0; number < most; ++number) {
        const std::int32_t length = on_tiles(heading.x != 0 ? random_.between(140, 330) : random_.between(110, 210));
        const Point end{at.x + heading.x * length, at.y + heading.y * length};
        Box box{std::min(at.x, end.x) - thick / 2, std::min(at.y, end.y) - thick / 2, std::max(at.x, end.x) + thick / 2,
                std::max(at.y, end.y) + thick / 2};
        Box near{box.left - GAP, box.top - GAP, box.right + GAP, box.bottom + GAP};

        if (number == 0) {  // the first leg touches what it grows from
            if (start == CrookStart::ROOF) {
                box.top = at.y;
                near.top = at.y + 1;
            } else if (start == CrookStart::GROUND) {
                box.bottom = at.y;
                near.bottom = at.y - 1;
            } else if (heading.x > 0) {
                box.left = at.x;
                near.left = at.x;
            } else {
                box.right = at.x;
                near.right = at.x;
            }
        }

        if (!canvas_.is_free(near.left, near.top, near.right, near.bottom)) {
            break;
        }

        legs.push_back({box, heading});
        at = end;
        const std::int32_t next_turn = random_.chance(65) ? turn : -turn;
        heading = {heading.y * next_turn, heading.x * next_turn};
    }

    return legs;
}

bool PlatformsMap::add_crook() {
    const std::int32_t thick = random_.pick({24, 32, 32, 48});
    const CrookStart start =
        pick_weighted<CrookStart>(random_, {{CrookStart::WALL, 5}, {CrookStart::ROOF, 3}, {CrookStart::GROUND, 3}});
    Point heading;
    const std::optional<Point> from = start_crook(start, thick, heading);

    if (!from) {
        return false;
    }

    const std::vector<Leg> legs = lay_crook(start, thick, *from, heading);

    if (legs.size() < 2) {
        return false;
    }

    for (const auto& [box, along] : legs) {
        canvas_.rect(box.left, box.top - (start == CrookStart::ROOF ? 4 : 0), box.right,
                     box.bottom + (start == CrookStart::GROUND ? 4 : 0));

        if (along.x != 0) {
            add_top(box.top, box.left + thick, box.right - thick);
            add_underside(box.bottom, box.left + thick, box.right - thick);
        } else {
            add_grips(box);
        }
    }

    const auto& [box, along] = legs.back();

    if (along.x != 0) {  // a lip at the free end
        const std::int32_t tip = along.x > 0 ? box.right : box.left;
        const std::int32_t top = box.top - random_.pick({0, 16, 32});
        const std::int32_t bottom = box.bottom + random_.pick({0, 0, 24});
        canvas_.rect(tip, top, tip - along.x * TILE, bottom);
    }

    return true;
}

// Small ledges on both sides of an upright wall.
void PlatformsMap::add_grips(const Box& wall) {
    for (const std::int32_t side : {-1, 1}) {
        const std::int32_t edge = side < 0 ? wall.left : wall.right;
        std::int32_t y = wall.top + random_.between(30, 60);

        while (y < wall.bottom - 50) {
            const std::int32_t length = random_.pick({18, 28, 44});

            if (canvas_.is_free(edge + side, y - 40, edge + side * (length + WALK), y + 50) && random_.chance(70)) {
                canvas_.rect(edge - side * 3, y, edge + side * length, y + 12);
            }

            y += random_.between(60, 90);
        }
    }
}

bool PlatformsMap::add_slab() {
    std::vector<BoxSize> parts(random_.pick({std::size_t{2}, std::size_t{3}, std::size_t{3}}));
    std::int32_t wide = 0;
    std::int32_t tall = 0;

    for (BoxSize& part : parts) {
        part.width = on_tiles(random_.between(64, 130));
        part.height = on_tiles(random_.between(60, 150));
        wide += part.width;
        tall = std::max(tall, part.height);
    }

    const bool grounded = random_.chance(60);
    const std::int32_t x = on_tiles(random_.between(side_ + 40, MAP_WIDTH - side_ - 40 - wide));
    const std::int32_t right = x + wide;
    const std::optional<std::int32_t> base =
        grounded ? ground_at(x, right) : std::optional(on_tiles(random_.between(230, 460)));

    if (!base || !canvas_.is_free(x - 56, *base - tall - 60, right + 56, grounded ? *base - 5 * TILE : *base + 60)) {
        return false;
    }

    std::int32_t left = x;

    for (const BoxSize& part : parts) {
        canvas_.rect(left, *base - part.height, left + part.width, grounded ? MAP_HEIGHT : *base);
        add_top(*base - part.height, left, left + part.width);
        left += part.width;
    }

    if (!grounded) {
        add_underside(*base, x, right);
    }

    for (const bool on_left : {true, false}) {  // a room in the foot of each side
        const std::int32_t height = on_left ? parts.front().height : parts.back().height;

        if (height < 76 || !random_.chance(75)) {
            continue;
        }

        const std::int32_t deep = random_.between(44, 84);
        const std::int32_t up = random_.between(34, 46);
        const std::int32_t floor = *base - random_.pick({12, 24});
        const std::int32_t room = on_left ? x - 1 : right - deep;
        canvas_.rect(room, floor - up, room + deep + 1, floor, Paint::AIR);

        if (random_.chance(50)) {
            const std::int32_t lip = on_left ? x : right - 9;
            canvas_.rect(lip, floor - 9, lip + 9, floor);
        }
    }

    return true;
}

bool PlatformsMap::add_ramp() {
    const std::int32_t run = random_.between(120, 200);
    const std::int32_t left_flat = on_tiles(random_.between(64, 170));
    const std::int32_t right_flat = on_tiles(random_.between(64, 170));
    const std::int32_t wide = run + left_flat + right_flat;
    const std::int32_t x = on_tiles(random_.between(side_ + 50, MAP_WIDTH - side_ - 50 - wide));
    const std::int32_t y = on_tiles(random_.between(130, floor_ - run - 100));

    if (!canvas_.is_free(x - 50, y - 60, x + wide + 50, y + run + thick_ + 56)) {
        return false;
    }

    const bool down = random_.chance(50);
    const std::int32_t left_y = down ? y : y + run;
    const std::int32_t right_y = down ? y + run : y;
    const std::int32_t from = x + left_flat;
    const std::int32_t to = from + run;
    const std::int32_t lean = thick_ / 2 + 2;
    canvas_.rect(x, left_y, from, left_y + thick_);
    canvas_.rect(to, right_y, x + wide, right_y + thick_);
    canvas_.polygon(
        {{from - 2, left_y}, {to + 2, right_y}, {to + 2, right_y + thick_ + lean}, {from - 2, left_y + thick_ + lean}});
    add_top(left_y, x, from);
    add_top(right_y, to, x + wide);
    add_underside(left_y + thick_, x, from - lean);
    add_underside(right_y + thick_, to + lean, x + wide);
    return true;
}

bool PlatformsMap::add_pyramid() {
    const std::int32_t steps = random_.between(3, 5);
    const std::int32_t tread = TILE * random_.pick({1, 2, 2});
    const std::int32_t rise = TILE * random_.pick({1, 2});
    const std::int32_t cap = on_tiles(random_.between(48, 110));
    const bool half = random_.chance(50);  // stairs on one side only
    const std::int32_t wide = cap + steps * tread * (half ? 1 : 2);
    const std::int32_t tall = (steps + 1) * rise;
    const std::int32_t x = on_tiles(random_.between(60, MAP_WIDTH - 60 - wide));
    const std::int32_t right = x + wide;
    const std::optional<std::int32_t> ground = ground_at(x, right);

    if (!ground || !canvas_.is_free(x - 40, *ground - tall - WALK, right + 40, *ground - std::min(tall, 6 * TILE))) {
        return false;
    }

    const std::int32_t y = *ground;
    const bool stairs_left = random_.chance(50);
    const std::int32_t left_tread = !half || stairs_left ? tread : 0;
    const std::int32_t right_tread = !half || !stairs_left ? tread : 0;

    for (std::int32_t step = 0; step <= steps; ++step) {
        canvas_.rect(x + step * left_tread, y - (step + 1) * rise, right - step * right_tread,
                     step == 0 ? MAP_HEIGHT : y - step * rise + 1);
    }

    add_top(y - tall, x + steps * left_tread, right - steps * right_tread);

    if (tall > 70) {  // a way in from the straight side
        const std::int32_t deep = random_.between(40, 64);

        if (half) {
            const std::int32_t room = stairs_left ? right - deep : x;
            canvas_.rect(room, y - 50, room + deep, y - 10, Paint::AIR);
        }
    }

    return true;
}

bool PlatformsMap::add_hill() {
    const std::int32_t wide = on_tiles(random_.between(170, 320));
    const std::int32_t tall = on_tiles(random_.between(70, 150));
    const std::int32_t x = on_tiles(random_.between(30, MAP_WIDTH - 30 - wide));
    const std::int32_t right = x + wide;
    const std::optional<std::int32_t> ground = ground_at(x, right);

    if (!ground || !canvas_.is_free(x - 50, *ground - tall - WALK, right + 50, *ground - 5 * TILE)) {
        return false;
    }

    const std::int32_t y = *ground;
    canvas_.rect(x, y - tall, right, MAP_HEIGHT);
    add_top(y - tall, x, right);

    if (random_.chance(60)) {  // a lower step beside it
        const bool left = random_.chance(50);
        const std::int32_t step = on_tiles(random_.between(50, 110));
        const std::int32_t step_left = left ? x - step : right;
        canvas_.rect(step_left, y - tall / 2, step_left + step, MAP_HEIGHT);
    }

    if (tall >= 96) {
        const std::int32_t deep = random_.between(50, 90);
        const std::int32_t high = random_.between(34, 44);
        const bool left = random_.chance(50);
        const std::int32_t top = y - tall + 26;
        const std::int32_t room = left ? x - 1 : right - deep;
        canvas_.rect(room, top, room + deep + 1, top + high, Paint::AIR);

        if (random_.chance(50)) {
            const std::int32_t lip = left ? x : right - 8;
            canvas_.rect(lip, top + high - 9, lip + 8, top + high);
        }
    }

    return true;
}

bool PlatformsMap::add_tower() {
    const std::int32_t wide = on_tiles(random_.between(32, 80));
    const std::int32_t tall = on_tiles(random_.between(270, 430));
    const std::int32_t x = on_tiles(random_.between(230, MAP_WIDTH - 230 - wide));
    const std::int32_t right = x + wide;
    const std::optional<std::int32_t> ground = ground_at(x - 10, right + 10);

    if (!ground || !canvas_.is_free(x - 130, *ground - tall - 60, right + 130, *ground - 5 * TILE)) {
        return false;
    }

    const std::int32_t y = *ground;
    const std::int32_t top = y - tall;
    canvas_.rect(x, top, right, MAP_HEIGHT);

    if (wide >= 64 && random_.chance(50)) {  // a shaft down the middle, open at both ends
        const std::int32_t middle = x + wide / 2;
        canvas_.rect(middle - 9, top - 1, middle + 9, y - 2 * TILE, Paint::AIR);
        canvas_.rect(middle - 9, y - 2 * TILE - 40, right + 1, y - 2 * TILE, Paint::AIR);
    }

    std::int32_t side = random_.side();
    std::int32_t shelf = top + random_.pick({0, TILE});

    while (shelf < y - 100) {
        const std::int32_t sides = random_.chance(35) ? 2 : 1;

        for (std::int32_t count = 0; count < sides; ++count) {
            const std::int32_t length = on_tiles(random_.between(56, 120));
            const std::int32_t left = side < 0 ? x - length : right;
            canvas_.rect(left, shelf, left + length, shelf + thick_);
            add_top(shelf, left, left + length);
            add_underside(shelf + thick_, left, left + length);

            if (random_.chance(60)) {
                const std::int32_t tip = side < 0 ? left : left + length - 8;
                canvas_.rect(tip, shelf - random_.between(10, 18), tip + 8, shelf + 2);
            }

            side = -side;
        }

        // The next shelf starts on the other side than this one did.
        side = sides == 2 ? -side : side;
        shelf += on_tiles(random_.between(74, 112));
    }

    return true;
}

bool PlatformsMap::add_tree() {
    const std::int32_t wide = on_tiles(random_.between(110, 170));
    const std::int32_t layers = random_.between(3, 4);
    const std::int32_t trunk = on_tiles(random_.between(90, 190));
    const std::int32_t x = on_tiles(random_.between(50, MAP_WIDTH - 50 - wide));
    const std::int32_t right = x + wide;
    const std::int32_t tall = trunk + layers * TILE;
    const std::optional<std::int32_t> ground = ground_at(x, right);

    if (!ground || !canvas_.is_free(x - WALK, *ground - tall - WALK, right + WALK, *ground - 5 * TILE)) {
        return false;
    }

    const std::int32_t y = *ground;
    const std::int32_t middle = x + wide / 2;
    canvas_.rect(middle - 8, y - trunk - 2, middle + 8, MAP_HEIGHT);

    for (std::int32_t layer = 0; layer < layers; ++layer) {
        const std::int32_t inset = layer * TILE * (layer > 1 ? 2 : 1);
        canvas_.rect(x + inset, y - trunk - (layer + 1) * TILE, right - inset, y - trunk - layer * TILE + 1);
    }

    if (trunk > 120) {
        const std::int32_t side = random_.side();
        const std::int32_t branch = y - trunk / 2;
        canvas_.rect(middle, branch, middle + side * 58, branch + 10);
        canvas_.rect(middle + side * 36, branch - 12, middle + side * 58, branch + 2);
    }

    return true;
}

bool PlatformsMap::add_hull() {
    const std::int32_t wide = on_tiles(random_.between(210, 350));
    const std::int32_t rows = random_.between(3, 5);
    const std::int32_t x = on_tiles(random_.between(side_ + 50, MAP_WIDTH - side_ - 50 - wide));
    const std::int32_t y = on_tiles(random_.between(170, floor_ - 190));
    const std::int32_t mast = on_tiles(random_.between(70, 110));
    const std::int32_t right = x + wide;

    if (!canvas_.is_free(x - 56, y - mast - 46, right + 56, y + rows * TILE + 52)) {
        return false;
    }

    // The bow is the side that rises. The hull narrows in steps below it.
    const std::int32_t bow = random_.side();
    std::int32_t inset = 0;

    for (std::int32_t row = 0; row < rows; ++row) {
        if (row > 0) {
            inset += 8 * random_.between(1, 1 + 2 * row);
        }

        canvas_.rect(x + inset, y + row * TILE, right - std::min(inset, 40 + 8 * row), y + (row + 1) * TILE + 1);
    }

    const std::int32_t front = bow < 0 ? x : right;
    canvas_.rect(front, y - TILE, front - bow * 56, y + 2);
    canvas_.rect(front + bow * 22, y - TILE, front - bow * 20, y - TILE + 9);

    // The cabin at the stern opens towards the bow.
    const std::int32_t stern = bow < 0 ? right : x;
    const std::int32_t cabin = random_.between(64, 92);
    const std::int32_t cabin_left = bow < 0 ? stern - cabin : stern;
    const std::int32_t room = bow < 0 ? cabin_left - 1 : cabin_left + 12;
    canvas_.rect(cabin_left, y - 54, cabin_left + cabin, y + 2);
    canvas_.rect(room, y - 44, room + cabin - 11, y, Paint::AIR);
    const std::int32_t eaves = bow < 0 ? cabin_left - 14 : cabin_left;
    canvas_.rect(eaves, y - 60, eaves + cabin + 14, y - 50);

    const std::int32_t mast_x = x + wide / 2 + random_.between(-16, 16);
    canvas_.rect(mast_x - 5, y - mast, mast_x + 5, y + 2);
    canvas_.rect(mast_x - 26, y - mast, mast_x + 26, y - mast + 9);

    // The propeller.
    canvas_.rect(stern + bow * 4, y + 6, stern - bow * 26, y + 12);
    canvas_.rect(stern - bow * 20, y - 8, stern - bow * 26, y + 26);
    add_top(y, bow < 0 ? x + 60 : x + cabin, bow < 0 ? right - cabin : right - 60);
    add_underside(y + rows * TILE, x + inset, right - inset);
    return true;
}

bool PlatformsMap::add_keep() {
    const std::int32_t wide = on_tiles(random_.between(130, 230));
    const std::int32_t tall = on_tiles(random_.between(110, 170));
    const std::int32_t x = on_tiles(random_.between(side_ + 50, MAP_WIDTH - side_ - 50 - wide));
    const std::int32_t y = on_tiles(random_.between(130, 400));
    const std::int32_t right = x + wide;
    const std::int32_t bottom = y + tall;

    if (!canvas_.is_free(x - 56, y - 64, right + 56, bottom + 60)) {
        return false;
    }

    canvas_.rect(x, y, right, bottom);

    for (std::int32_t tooth = x; tooth < right - 8; tooth += 2 * TILE) {
        canvas_.rect(tooth, y - 14, std::min(tooth + TILE, right), y + 2);
    }

    const bool left = random_.chance(50);
    const std::int32_t high = random_.between(44, 56);
    const std::int32_t floor = bottom - random_.pick({18, 24});
    const std::int32_t room = left ? x - 1 : x + 20;
    canvas_.rect(room, floor - high, room + wide - 19, floor, Paint::AIR);
    const std::int32_t lip = left ? x : right - 10;
    canvas_.rect(lip, floor - random_.pick({10, 10, high - 34}), lip + 10, floor + 1);

    if (wide > 150) {  // a post with a ledge inside
        const std::int32_t middle = x + wide / 2;
        canvas_.rect(middle - 22, floor - high + 12, middle + 22, floor - high + 20);
        canvas_.rect(middle - 4, floor - high - 1, middle + 4, floor - high + 14);
    }

    if (tall >= 140) {
        const std::int32_t loft = left ? right - 44 : x - 1;
        canvas_.rect(loft, y + 24, loft + 45, y + 56, Paint::AIR);
    }

    if (random_.chance(50)) {
        for (std::int32_t spike = x + 6; spike < right - 14; spike += 26) {
            canvas_.polygon(
                {{spike, bottom - 1}, {spike + 14, bottom - 1}, {spike + 7, bottom + random_.between(14, 26)}});
        }
    } else {
        add_underside(bottom, x, right);
    }

    return true;
}

bool PlatformsMap::add_machine() {
    const std::int32_t wide = on_tiles(random_.between(96, 180));
    const std::int32_t tall = on_tiles(random_.between(70, 130));
    const std::int32_t x = on_tiles(random_.between(side_ + 60, MAP_WIDTH - side_ - 60 - wide));
    const std::int32_t y = on_tiles(random_.between(110, 430));
    const std::int32_t arm = on_tiles(random_.between(70, 130));
    const std::int32_t side = random_.side();
    const std::int32_t right = x + wide;
    const std::int32_t bottom = y + tall;

    if (!canvas_.is_free(x - (side < 0 ? arm : 0) - WALK, y - 60, right + (side < 0 ? 0 : arm) + WALK, bottom + 56)) {
        return false;
    }

    canvas_.rect(x, y, right, bottom);
    const std::int32_t edge = side < 0 ? x : right;
    const std::int32_t tip = edge + side * arm;
    canvas_.rect(edge - side * 4, y + 14, tip, y + 26);
    canvas_.rect(tip, y + 14, tip - side * 12, y + random_.between(44, 60));
    const std::int32_t back = side < 0 ? right : x;
    canvas_.rect(back - side, bottom - 46, back + side * 44, bottom - 12, Paint::AIR);
    add_top(y, x, right);

    // It hangs from the roof when that is near and nothing is in the way,
    // else it may stand on a leg.
    const std::int32_t middle = x + wide / 2;
    const std::optional<std::int32_t> below = canvas_.land_below(middle - 6, middle + 6, bottom + 1);

    if (y < 260 && canvas_.is_free(middle - 6, roof_ + 1, middle + 6, y - 1) &&
        canvas_.is_filled(middle - 6, 1, middle + 6, roof_ - 1)) {
        canvas_.rect(middle - 5, 0, middle + 5, y + 2);
    } else if (below && *below - bottom > 60 && random_.chance(60)) {
        canvas_.rect(middle - 7, bottom - 2, middle + 7, *below + 2);
    }

    if (random_.chance(40)) {
        canvas_.polygon({{x, bottom + 1}, {x, bottom - 26}, {x + 26, bottom + 1}}, Paint::AIR);
    }

    return true;
}

void PlatformsMap::fill_levels() {
    constexpr std::int32_t LEVELS = 3;
    constexpr std::int32_t TRIES = 10;
    constexpr std::int32_t TRIES_PER_LENGTH = 3;
    const std::int32_t inner_right = MAP_WIDTH - side_;
    const std::int32_t first = random_.between(120, 160);
    const std::int32_t last = floor_ - random_.between(120, 150);

    for (std::int32_t level = 0; level < LEVELS; ++level) {
        const std::int32_t level_y = first + (last - first) * level / (LEVELS - 1);
        std::int32_t x = side_ + (random_.chance(50) ? 0 : random_.between(60, 220));

        while (x < inner_right - 80) {
            const Stretch lengths = random_.pick({Stretch{90, 170}, Stretch{200, 320}, Stretch{280, 460}});
            std::int32_t length = on_tiles(random_.between(lengths.from, lengths.to));

            if (x + length > inner_right - 70) {  // the last one joins the wall or stops short
                length = random_.chance(50) ? inner_right - x : inner_right - 80 - x;

                if (length < 70) {
                    break;
                }
            }

            bool added = false;

            for (std::int32_t attempt = 1; attempt <= TRIES && !added; ++attempt) {
                const std::int32_t y = on_tiles(level_y + random_.between(-44, 44));
                added = add_shelf(pick_weighted(random_, shelves_), x, y, length);

                if (!added && attempt % TRIES_PER_LENGTH == 0) {
                    length = std::max(112, on_tiles(length * 3 / 4));
                }
            }

            x += added ? length + random_.between(80, 200) : 40;
        }
    }
}

bool PlatformsMap::has_shelf_room(ShelfKind kind, const Shelf& shelf) const {
    // How far the kind reaches above the shelf and below it.
    std::int32_t above = 0;
    std::int32_t below = 0;
    bool wants_length = true;

    switch (kind) {
    case ShelfKind::STAIRS:
        above = 4 * TILE;
        break;
    case ShelfKind::SLOPE:
        above = 70;
        below = 70;
        break;
    case ShelfKind::ROOM:
        above = 76;
        break;
    case ShelfKind::BELT:
        below = 10;
        break;
    case ShelfKind::CLUMP:
        below = 3 * TILE;
        wants_length = false;
        break;
    case ShelfKind::TEETH:
        above = 14;
        wants_length = false;
        break;
    default:  // ShelfKind::FLAT
        wants_length = false;
        break;
    }

    const std::int32_t right = shelf.x + shelf.length;
    const std::int32_t clear_left = shelf.x == side_ ? shelf.x : shelf.x - 60;
    const std::int32_t clear_right = right == MAP_WIDTH - side_ ? right : right + 60;
    return (!wants_length || shelf.length >= 130) &&
           canvas_.is_free(std::max(clear_left, 0), shelf.y - 52 - above, std::min(clear_right, MAP_WIDTH),
                           shelf.y + thick_ + 52 + below);
}

bool PlatformsMap::add_shelf(ShelfKind kind, std::int32_t x, std::int32_t y, std::int32_t length) {
    const std::int32_t right = x + length;
    Shelf shelf{.x = x, .y = y, .length = length, .top = {x, right}, .underside = {x, right}};

    if (!has_shelf_room(kind, shelf)) {
        return false;
    }

    // The wall must be there to hold a shelf that touches it.
    if (x == side_) {
        canvas_.rect(0, y - 24, side_, y + thick_ + 24);
    }

    if (right == MAP_WIDTH - side_) {
        canvas_.rect(right, y - 24, MAP_WIDTH, y + thick_ + 24);
    }

    canvas_.rect(x, y, right, y + thick_);
    shape_shelf(kind, shelf);

    if (capped_ && (kind == ShelfKind::FLAT || kind == ShelfKind::CLUMP || kind == ShelfKind::STAIRS)) {
        canvas_.rect(x, y - 4, x + 12, y + thick_ + 4);
        canvas_.rect(right - 12, y - 4, right, y + thick_ + 4);
    }

    add_top(y, shelf.top.from, shelf.top.to);
    add_underside(y + thick_, shelf.underside.from, shelf.underside.to);
    return true;
}

void PlatformsMap::shape_shelf(ShelfKind kind, Shelf& shelf) {
    const std::int32_t right = shelf.x + shelf.length;

    switch (kind) {
    case ShelfKind::FLAT:
        break;
    case ShelfKind::STAIRS:
        shape_stairs(shelf);
        break;
    case ShelfKind::SLOPE:
        shape_slope(shelf);
        break;
    case ShelfKind::CLUMP:
        shape_clump(shelf);
        break;
    case ShelfKind::ROOM:
        shape_room(shelf);
        break;
    case ShelfKind::TEETH:
        for (std::int32_t tooth = shelf.x; tooth < right - 6; tooth += 2 * TILE) {
            canvas_.rect(tooth, shelf.y - 13, std::min(tooth + TILE, right), shelf.y + 2);
        }

        shelf.top = {};
        break;
    default:  // ShelfKind::BELT: rollers with gaps too small for a worm to matter
        for (std::int32_t roller = shelf.x + 10; roller < right - 26; roller += 48) {
            canvas_.rect(roller, shelf.y + thick_ - 1, roller + 16, shelf.y + thick_ + 9);
        }

        canvas_.disc(shelf.x, shelf.y + thick_ / 2 + 3, thick_ / 2 + 6);
        canvas_.disc(right, shelf.y + thick_ / 2 + 3, thick_ / 2 + 6);
        shelf.underside = {};
        break;
    }
}

void PlatformsMap::shape_stairs(Shelf& shelf) {
    const std::int32_t steps = random_.between(2, 4);
    const bool on_left = random_.chance(50);

    for (std::int32_t step = 0; step < steps; ++step) {
        const std::int32_t wide = (steps - step) * 2 * TILE;
        const std::int32_t left = on_left ? shelf.x : shelf.x + shelf.length - wide;
        canvas_.rect(left, shelf.y - (step + 1) * TILE, left + wide, shelf.y + 2);
    }

    if (on_left) {
        shelf.top.from += steps * 2 * TILE;
    } else {
        shelf.top.to -= steps * 2 * TILE;
    }
}

// One end of the shelf bends up or down and goes on level.
void PlatformsMap::shape_slope(Shelf& shelf) {
    const std::int32_t side = random_.side();
    const std::int32_t rise = random_.side();
    const std::int32_t run = on_tiles(random_.between(48, 70));
    const std::int32_t y = shelf.y;
    const std::int32_t edge = side < 0 ? shelf.x : shelf.x + shelf.length;
    const std::int32_t inner = edge - side * run;
    const std::int32_t end = y + rise * run;
    canvas_.rect(edge, y - 1, inner, y + thick_ + 1, Paint::AIR);
    canvas_.polygon({{inner, y}, {edge, end}, {edge, end + thick_}, {inner, y + thick_ - 1}});
    canvas_.rect(edge, end, edge + side * 26, end + thick_);

    if (side < 0) {
        shelf.top.from += run;
    } else {
        shelf.top.to -= run;
    }

    shelf.underside = shelf.top;
}

void PlatformsMap::shape_clump(Shelf& shelf) {
    const std::int32_t rows = random_.between(1, 3);
    const std::int32_t right = shelf.x + shelf.length;
    const std::int32_t low = shelf.y + thick_;
    std::int32_t inset = 0;

    for (std::int32_t row = 0; row < rows; ++row) {
        inset += TILE * random_.between(0, 2);

        if (shelf.length - 2 * inset < 40) {
            break;
        }

        canvas_.rect(shelf.x + inset, low - 1, right - inset, low + (row + 1) * TILE);
    }

    shelf.underside = {};
}

void PlatformsMap::shape_room(Shelf& shelf) {
    const std::int32_t wide = std::min(shelf.length, on_tiles(random_.between(100, 170)));
    const std::int32_t left = random_.chance(50) ? shelf.x : shelf.x + shelf.length - wide;
    const bool back_left = random_.chance(50);
    const std::int32_t back = back_left ? left : left + wide - 12;
    const std::int32_t front = back_left ? left + wide - 12 : left;
    const std::int32_t y = shelf.y;
    canvas_.rect(left, y - 66, left + wide, y - 54);
    canvas_.rect(back, y - 66, back + 12, y + 2);
    canvas_.rect(front, y - 66, front + 12, y - 66 + random_.pick({12, 24}));
    canvas_.rect(front, y - 10, front + 12, y + 2);

    if (left == shelf.x) {
        shelf.top.from += wide;
    } else {
        shelf.top.to = left;
    }
}

void PlatformsMap::grow_from_walls() {
    for (const std::int32_t side : {1, -1}) {
        const std::int32_t wall = side > 0 ? side_ : MAP_WIDTH - side_;
        std::int32_t y = random_.between(roof_ + 50, 170);

        while (y < floor_ - 110) {
            const WallPiece piece = pick_weighted<WallPiece>(
                random_, {{WallPiece::SHELF, 4}, {WallPiece::BLOCK, 3}, {WallPiece::BOX, 3}, {WallPiece::NONE, 2}});
            Stretch lengths;
            Stretch heights;

            if (piece == WallPiece::SHELF) {
                lengths = {50, 130};
                heights = {14, 14};
            } else if (piece == WallPiece::BLOCK) {
                lengths = {32, 90};
                heights = {40, 100};
            } else if (piece == WallPiece::BOX) {
                lengths = {70, 130};
                heights = {62, 84};
            }

            std::int32_t length = random_.between(lengths.from, lengths.to);
            std::int32_t tall = random_.between(heights.from, heights.to);

            if (piece == WallPiece::BLOCK) {
                length = on_tiles(length);
                tall = on_tiles(tall);
            }

            if (piece == WallPiece::NONE || y + tall >= floor_ - 60 ||
                !canvas_.is_free(wall, y - 48, wall + side * (length + WALK), y + tall + 48) ||
                !canvas_.is_filled(wall - side * 2, y, wall - side * 8, y + tall)) {
                y += 30;
                continue;
            }

            const std::int32_t tip = wall + side * length;
            draw_wall_piece(piece, side, wall, {y, std::min(wall, tip), std::max(wall, tip)}, tall);
            add_top(y, std::min(wall, tip - side * 10), std::max(wall, tip - side * 10));
            y += tall + random_.between(80, 190);
        }
    }
}

void PlatformsMap::draw_wall_piece(WallPiece piece, std::int32_t side, std::int32_t wall, const Surface& at,
                                   std::int32_t tall) {
    const auto [y, left, right] = at;
    const std::int32_t foot = wall - side * 4;
    const std::int32_t tip = side > 0 ? right : left;
    const std::int32_t bottom = y + tall;

    if (piece == WallPiece::SHELF) {
        canvas_.rect(foot, y, tip, bottom);
        const std::int32_t lip_top = y - random_.pick({0, 12, 20});
        const std::int32_t lip_bottom = y + random_.pick({14, 14, 34});
        canvas_.rect(tip, lip_top, tip - side * 9, lip_bottom);
    } else if (piece == WallPiece::BLOCK) {
        canvas_.rect(foot, y, tip, bottom);

        if (random_.chance(50) && right - left > 40) {
            canvas_.rect(tip, y, tip - side * TILE, y + TILE, Paint::AIR);
        }

        add_underside(bottom, left, right);
    } else {  // a room open to the middle of the map
        canvas_.rect(foot, y, tip, y + 14);
        canvas_.rect(foot, bottom - 14, tip, bottom);
        canvas_.rect(tip, bottom - random_.pick({14, 26}), tip - side * 10, bottom);
    }
}

void PlatformsMap::hold_up_shelves() {
    std::int32_t wanted = random_.pick({1, 2, 3, 4});
    std::vector<Surface> shelves = undersides_;
    std::erase_if(shelves, [](const Surface& shelf) { return shelf.right - shelf.left <= 60 || shelf.y <= 90; });
    random_.shuffle(shelves);

    for (const Surface& shelf : shelves) {
        if (wanted == 0) {
            break;
        }

        const std::int32_t x = random_.between(shelf.left + 20, shelf.right - 20);
        const std::int32_t half = random_.pick({8, 12, 16}) / 2;
        const std::int32_t from = shelf.y + 2;
        const std::int32_t fall = canvas_.land_below(x - half, x + half, from).value_or(MAP_HEIGHT) - from;
        const std::int32_t foot = shelf.y + fall + 4;

        if (fall <= 60 || fall >= 330 || !canvas_.is_free(x - 40, shelf.y + 3, x + 40, shelf.y + fall - 30) ||
            !canvas_.is_filled(x - 8, foot, x + 8, foot + 5)) {
            continue;
        }

        canvas_.rect(x - half, shelf.y - 2, x + half, foot);
        --wanted;

        if (fall > 130 && random_.chance(60)) {
            const std::int32_t side = random_.side();
            const std::int32_t y = shelf.y + random_.between(50, fall - 60);

            if (canvas_.is_free(x + side * (half + 1), y - 36, x + side * 90, y + 48)) {
                canvas_.rect(x, y, x + side * 50, y + 9);
                canvas_.rect(x + side * 42, y - 12, x + side * 50, y + 2);
            }
        }
    }
}

void PlatformsMap::add_fittings() {
    for (const Surface& top : tops_) {
        std::int32_t x = top.left + random_.between(6, 40);

        while (x < top.right - 18) {
            const std::int32_t wide = stand_piece(pick_weighted(random_, top_pieces_), x, top.y, top.right);
            x += wide != 0 ? wide + random_.between(30, 100) : 16;
        }
    }

    for (const Surface& underside : undersides_) {
        std::int32_t x = underside.left + random_.between(14, 60);

        while (x < underside.right - 24) {
            const std::int32_t wide =
                hang_piece(pick_weighted(random_, under_pieces_), x, underside.y, underside.right);
            x += wide != 0 ? wide + random_.between(50, 160) : 26;
        }
    }
}

std::int32_t PlatformsMap::stand_piece(TopPiece piece, std::int32_t x, std::int32_t y, std::int32_t limit) {
    const auto has_room = [&](std::int32_t wide, std::int32_t tall) {
        return x + wide <= limit - 2 && canvas_.is_free(x - 12, y - tall - 38, x + wide + 12, y - 1) &&
               canvas_.is_filled(x, y + 1, x + wide, y + 8);
    };

    switch (piece) {
    case TopPiece::PIPE: {
        constexpr std::int32_t WIDE = 40;
        const std::int32_t tall = on_tiles(random_.between(30, 66));

        if (!has_room(WIDE, tall)) {
            return 0;
        }

        canvas_.rect(x + 5, y - tall, x + WIDE - 5, y + 2);
        canvas_.rect(x, y - tall, x + WIDE, y - tall + 14);
        return WIDE;
    }
    case TopPiece::BLOCK: {
        const std::int32_t wide = random_.pick({16, 32, 32, 48});
        const std::int32_t tall = random_.pick({16, 16, 32});

        if (!has_room(wide, tall)) {
            return 0;
        }

        canvas_.rect(x, y - tall, x + wide, y + 2);
        return wide;
    }
    case TopPiece::BUSH: {
        const std::int32_t wide = on_tiles(random_.between(48, 96));

        if (!has_room(wide, 36)) {
            return 0;
        }

        canvas_.rect(x, y - 12, x + wide, y + 2);
        canvas_.rect(x + 8, y - 24, x + wide - 8, y);
        canvas_.rect(x + 22, y - 33, x + wide - 22, y);
        return wide;
    }
    case TopPiece::POST: {
        constexpr std::int32_t WIDE = 28;
        const std::int32_t tall = random_.between(40, 72);

        if (!has_room(WIDE, tall)) {
            return 0;
        }

        canvas_.rect(x + 9, y - tall, x + 19, y + 2);
        canvas_.rect(x, y - tall, x + WIDE, y - tall + 10);
        return WIDE;
    }
    case TopPiece::STACK: {  // crates, two or three wide and stepped
        const std::int32_t crates = random_.between(2, 3);
        const std::int32_t size = random_.pick({20, 24});

        if (!has_room(crates * size, crates * size)) {
            return 0;
        }

        const bool up = random_.chance(50);

        for (std::int32_t crate = 0; crate < crates; ++crate) {
            const std::int32_t tall = (up ? crate + 1 : crates - crate) * size;
            canvas_.rect(x + crate * size, y - tall, x + (crate + 1) * size, y + 2);
        }

        return crates * size;
    }
    case TopPiece::HUT: {  // a small room with one door
        const std::int32_t wide = random_.between(64, 100);
        const std::int32_t tall = random_.between(46, 58);

        if (!has_room(wide, tall)) {
            return 0;
        }

        canvas_.rect(x, y - tall, x + wide, y + 2);
        const bool left = random_.chance(50);
        const std::int32_t room = left ? x - 1 : x + 12;
        canvas_.rect(room, y - tall + 12, room + wide - 11, y, Paint::AIR);
        const std::int32_t front = left ? x : x + wide - 10;
        canvas_.rect(front, y - tall, front + 10, y - tall + random_.pick({12, 24}));
        return wide;
    }
    default:  // TopPiece::TABLE
        break;
    }

    // A table: shelter underneath.
    const std::int32_t wide = random_.between(56, 92);
    const std::int32_t tall = random_.between(36, 46);

    if (!has_room(wide, tall)) {
        return 0;
    }

    canvas_.rect(x, y - tall, x + wide, y - tall + 9);
    canvas_.rect(x + wide / 2 - 5, y - tall, x + wide / 2 + 5, y + 2);
    return wide;
}

std::int32_t PlatformsMap::hang_piece(UnderPiece piece, std::int32_t x, std::int32_t y, std::int32_t limit) {
    const auto has_room = [&](std::int32_t wide, std::int32_t drop) {
        return x + wide <= limit - 2 && canvas_.is_free(x - 20, y + 1, x + wide + 20, y + drop + 50) &&
               canvas_.is_filled(x, y - 7, x + wide, y - 3);
    };

    switch (piece) {
    case UnderPiece::NONE:
        break;
    case UnderPiece::LAMP: {
        constexpr std::int32_t WIDE = 24;
        const std::int32_t drop = random_.between(30, 74);

        if (!has_room(WIDE, drop + 20)) {
            return 0;
        }

        canvas_.rect(x + 10, y - 3, x + 14, y + drop);
        canvas_.rect(x, y + drop - 2, x + WIDE, y + drop + 18);
        return WIDE;
    }
    case UnderPiece::BAR: {
        const std::int32_t wide = random_.between(50, 100);
        const std::int32_t drop = random_.between(28, 52);

        if (!has_room(wide, drop + 9)) {
            return 0;
        }

        canvas_.rect(x + wide / 2 - 5, y - 3, x + wide / 2 + 5, y + drop);
        canvas_.rect(x, y + drop, x + wide, y + drop + 9);
        canvas_.rect(x, y + drop - 10, x + 7, y + drop + 2);

        if (random_.chance(50)) {
            canvas_.rect(x + wide - 7, y + drop - 10, x + wide, y + drop + 2);
        }

        return wide;
    }
    case UnderPiece::SPIKES: {
        constexpr std::int32_t WIDE = 24;
        const std::int32_t spikes = random_.between(2, 4);

        if (!has_room(spikes * WIDE, 28)) {
            return 0;
        }

        for (std::int32_t left = x; left < x + spikes * WIDE; left += WIDE) {
            canvas_.polygon({{left, y - 3}, {left + 16, y - 3}, {left + 8, y + random_.between(16, 28)}});
        }

        return spikes * WIDE;
    }
    default: {  // UnderPiece::LUMP
        const std::int32_t wide = random_.pick({32, 48, 64});
        const std::int32_t drop = random_.pick({16, 32});

        if (!has_room(wide, drop)) {
            return 0;
        }

        canvas_.rect(x, y - 3, x + wide, y + TILE);

        if (drop > TILE) {
            canvas_.rect(x + TILE / 2, y, x + wide - TILE / 2, y + drop);
        }

        return wide;
    }
    }

    return 0;
}

void PlatformsMap::add_tile_rows() {
    constexpr std::int32_t TRIES = 40;

    for (std::int32_t attempt = 0; attempt < TRIES && tile_rows_ > 0; ++attempt) {
        const std::int32_t tiles = random_.between(2, 5);
        const std::int32_t step = random_.pick({2 * TILE, 3 * TILE});
        const std::int32_t size = random_.pick({TILE, TILE, 24});
        const std::int32_t wide = (tiles - 1) * step + size;
        const std::int32_t x = on_tiles(random_.between(side_ + 60, MAP_WIDTH - side_ - 60 - wide));
        const std::int32_t y = on_tiles(random_.between(90, 420));

        if (!canvas_.is_free(x - 52, y - 50, x + wide + 52, y + size + 50)) {
            continue;
        }

        --tile_rows_;

        if (random_.chance(40)) {  // all in one piece
            canvas_.rect(x, y, x + wide, y + size);
            continue;
        }

        for (std::int32_t left = x; left < x + wide; left += step) {
            canvas_.rect(left, y, left + size, y + size);
        }
    }
}

}  // namespace

Mask draw_platforms_map(math::RandomSource random) { return PlatformsMap(random).draw(); }

}  // namespace wh::map_generator
