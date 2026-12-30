// SPDX-License-Identifier: GPL-3.0-or-later
// Draws a Rooms map: the frame, the walls, then what stands and hangs on
// them. The numbers in the drawing functions are the pieces' own shapes and
// the spread of their sizes, in pixels.
#include <styles/rooms_map.hh>

#include <drawing/canvas.hh>
#include <drawing/openings.hh>
#include <drawing/weighted.hh>

#include <wh/math/random_source.hh>

#include <algorithm>
#include <array>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <set>
#include <utility>
#include <vector>

namespace wh::map_generator {

namespace {

// The grid the walls follow.
constexpr std::int32_t COLUMNS = 16;
constexpr std::int32_t ROWS = 6;

constexpr std::int32_t THOUSAND = 1000;

// A crossing of the grid. The outermost ones lie on the frame.
struct Node {
    std::int32_t column = 0;
    std::int32_t row = 0;

    friend bool operator==(const Node&, const Node&) = default;

    friend auto operator<=>(const Node& a, const Node& b) {
        if (const auto order = a.column <=> b.column; std::is_neq(order)) {
            return order;
        }

        return a.row <=> b.row;
    }
};

using WallPath = std::vector<Node>;

enum class Plan : std::uint8_t {
    GREAT_HALL,  // a long wall round the open room
    HALLS,       // long level walls
    MAZE,        // short walls all over
    SHAFTS,      // long upright walls
};

enum class FrameSide : std::uint8_t {
    ROOF,
    FLOOR,
    LEFT,
    RIGHT
};
enum class Look : std::uint8_t {
    PLAIN,
    BEADS,
    ROUGH,
    MIXED
};
enum class FloorPiece : std::uint8_t {
    NONE,
    BLOCK,
    STEP,
    TABLE,
    POST,
    RAMP,
    CABIN
};
enum class CeilingPiece : std::uint8_t {
    NONE,
    HANGER,
    HOOK,
    TEETH,
    BLOCK
};
enum class WallPiece : std::uint8_t {
    NONE,
    GRIPS,
    SHELF,
    POCKET
};
enum class Island : std::uint8_t {
    NONE,
    ROOM,
    CROSS,
    PAIR,
    RING,
    STAIRS,
    BAR
};

struct PlanShape {
    Stretch walls;          // how many crossings the walls take
    Stretch level_steps;    // how far a level stretch of a wall goes
    Stretch upright_steps;  // and an upright one
    std::array<std::uint32_t, 4> starts{};  // how often a wall starts at each side of the frame
};

PlanShape shape_of(Plan plan) {
    switch (plan) {
    case Plan::GREAT_HALL:
        return {{24, 34}, {1, 4}, {1, 3}, {4, 3, 2, 2}};
    case Plan::HALLS:
        return {{28, 38}, {3, 6}, {1, 1}, {2, 1, 4, 4}};
    case Plan::MAZE:
        return {{38, 46}, {1, 3}, {1, 2}, {4, 4, 2, 2}};
    default:  // Plan::SHAFTS
        break;
    }

    return {{26, 36}, {1, 2}, {3, 5}, {5, 5, 1, 1}};
}

// How large a piece may be. It has a width, then a height.
struct SizeRange {
    Stretch wide;
    Stretch tall;
};

SizeRange size_of(FloorPiece piece) {
    switch (piece) {
    case FloorPiece::BLOCK:
        return {{16, 40}, {12, 30}};
    case FloorPiece::STEP:
        return {{48, 76}, {32, 32}};
    case FloorPiece::TABLE:
        return {{60, 104}, {38, 50}};
    case FloorPiece::POST:
        return {{10, 10}, {28, 50}};
    case FloorPiece::RAMP:
        return {{50, 90}, {24, 40}};
    case FloorPiece::CABIN:
        return {{70, 100}, {44, 54}};
    default:  // FloorPiece::NONE
        return {{30, 30}, {0, 0}};
    }
}

constexpr std::int32_t TOOTH = 24;

SizeRange size_of(CeilingPiece piece) {
    switch (piece) {
    case CeilingPiece::HANGER:
        return {{50, 110}, {24, 34}};
    case CeilingPiece::HOOK:
        return {{34, 54}, {40, 70}};
    case CeilingPiece::TEETH:  // the width is in teeth
        return {{3, 5}, {16, 30}};
    case CeilingPiece::BLOCK:
        return {{40, 90}, {20, 40}};
    default:  // CeilingPiece::NONE
        return {{40, 40}, {0, 0}};
    }
}

// A straight stretch of a wall between two crossings.
struct Bar {
    bool upright = false;
    std::int32_t at = 0;    // the middle of its thickness
    std::int32_t from = 0;  // along its length
    std::int32_t to = 0;
    std::int32_t thick = 0;
};

bool is_on_frame(Node node) { return node.column == 0 || node.column == COLUMNS || node.row == 0 || node.row == ROWS; }

class RoomsMap {
public:
    explicit RoomsMap(math::RandomSource random);

    Mask draw() {
        draw_frame();
        lay_grid();
        keep_room_open();

        if (plan_ == Plan::GREAT_HALL) {
            build_great_hall();
        }

        build_cells();
        build_masses();
        grow_walls();
        add_island();
        furnish();
        return canvas_.land();
    }

private:
    void draw_frame();
    // The grid's lines are uneven, so that rooms differ in size.
    void lay_grid();
    [[nodiscard]] std::vector<std::int32_t> spread(std::int32_t end, std::int32_t count, std::int32_t shake);
    // One large room no wall may enter, for swinging about.
    void keep_room_open();
    // A long wall round the large room, open on the far side.
    void build_great_hall();
    // Small rooms on the roof or the floor, shut but for one door.
    void build_cells();
    // Solid blocks grown out of the frame, with a notch to hide in.
    void build_masses();

    // Walls only ever touch at the end they grow from, so no room is shut in.
    void grow_walls();
    [[nodiscard]] WallPath try_wall(const PlanShape& shape);
    [[nodiscard]] bool is_held(Node node) const;
    // How many walls already stand next to a path. Fewer is better.
    [[nodiscard]] std::int32_t crowding(const WallPath& path) const;
    void take_path(const WallPath& path);
    void draw_path(const WallPath& path);
    void draw_bar(const Bar& bar);

    void add_island();
    void draw_island(Island island, const Box& box);
    void draw_island_room(const Box& box, bool ring);

    void furnish();
    void cut_floor_holes();
    void furnish_floor(std::int32_t y, std::int32_t from, std::int32_t to);
    void draw_floor_piece(FloorPiece piece, const Box& box);
    void draw_step(const Box& box);
    void draw_cabin(const Box& box);
    void furnish_ceiling(std::int32_t y, std::int32_t from, std::int32_t to);
    void draw_ceiling_piece(CeilingPiece piece, const Box& box);
    void draw_hanger(const Box& box);
    void draw_hook(const Box& box);
    void furnish_wall(std::int32_t x, std::int32_t side, std::int32_t from, std::int32_t to);

    [[nodiscard]] std::int32_t x_of(std::int32_t column) const { return xs_[static_cast<std::size_t>(column)]; }

    [[nodiscard]] std::int32_t y_of(std::int32_t row) const { return ys_[static_cast<std::size_t>(row)]; }

    [[nodiscard]] bool is_taken(Node node) const { return used_.contains(node) || closed_.contains(node); }

    // A gap of about the size, wider on maps with less on their walls.
    [[nodiscard]] std::int32_t gap(std::int32_t low, std::int32_t high) {
        return random_.between(low, high) * THOUSAND / busy_;
    }

    math::RandomSource random_;
    Canvas canvas_;
    std::int32_t thick_;
    std::int32_t frame_thick_;
    Look look_;
    Plan plan_;
    std::int32_t busy_;           // how much there is on the walls, in thousandths
    std::uint32_t slope_chance_;  // of filling a wall's corner with a slope
    WeightedTable<FloorPiece> floor_pieces_;
    WeightedTable<CeilingPiece> ceiling_pieces_;
    WeightedTable<WallPiece> wall_pieces_;
    std::vector<std::int32_t> xs_;
    std::vector<std::int32_t> ys_;
    Box open_room_;  // in crossings
    std::set<Node> closed_;
    std::set<Node> used_;
    std::vector<Bar> bars_;
};

RoomsMap::RoomsMap(math::RandomSource random) : random_(random) {
    thick_ = random_.pick({12, 14, 16, 18, 20});
    frame_thick_ = thick_;
    look_ = pick_weighted<Look>(random_, {{Look::PLAIN, 4}, {Look::BEADS, 2}, {Look::ROUGH, 3}, {Look::MIXED, 3}});
    plan_ = random_.pick({Plan::GREAT_HALL, Plan::HALLS, Plan::MAZE, Plan::SHAFTS});
    busy_ = random_.between(550, THOUSAND);
    slope_chance_ = random_.pick({0U, 0U, 35U, 80U});
    floor_pieces_ = varied<FloorPiece>(random_,
                                       {{FloorPiece::BLOCK, 6},
                                        {FloorPiece::STEP, 3},
                                        {FloorPiece::TABLE, 4},
                                        {FloorPiece::POST, 2},
                                        {FloorPiece::RAMP, 3},
                                        {FloorPiece::CABIN, 2},
                                        {FloorPiece::NONE, 3}},
                                       FloorPiece::NONE);
    ceiling_pieces_ = varied<CeilingPiece>(random_,
                                           {{CeilingPiece::HANGER, 4},
                                            {CeilingPiece::HOOK, 3},
                                            {CeilingPiece::TEETH, 2},
                                            {CeilingPiece::BLOCK, 2},
                                            {CeilingPiece::NONE, 1}},
                                           CeilingPiece::NONE);
    wall_pieces_ = varied<WallPiece>(
        random_, {{WallPiece::GRIPS, 5}, {WallPiece::SHELF, 5}, {WallPiece::POCKET, 3}, {WallPiece::NONE, 2}},
        WallPiece::NONE);
}

void RoomsMap::draw_frame() {
    const std::int32_t thick = frame_thick_;
    canvas_.rect(0, 0, MAP_WIDTH, thick);
    canvas_.rect(0, MAP_HEIGHT - thick, MAP_WIDTH, MAP_HEIGHT);
    canvas_.rect(0, 0, thick, MAP_HEIGHT);
    canvas_.rect(MAP_WIDTH - thick, 0, MAP_WIDTH, MAP_HEIGHT);
    const std::int32_t roof_gaps = random_.pick({0, 0, 1, 2});

    for (const Stretch& gap : gaps_in(random_, {0, MAP_WIDTH}, {roof_gaps, 46, 110, 200})) {
        canvas_.rect(gap.from, 0, gap.to, thick, Paint::AIR);
    }

    for (const std::int32_t x : {0, MAP_WIDTH - thick}) {
        const std::int32_t wall_gaps = random_.pick({0, 1, 1});

        for (const Stretch& gap : gaps_in(random_, {80, MAP_HEIGHT - 60}, {wall_gaps, 40, 70, 60})) {
            canvas_.rect(x, gap.from, x + thick, gap.to, Paint::AIR);
        }
    }
}

std::vector<std::int32_t> RoomsMap::spread(std::int32_t end, std::int32_t count, std::int32_t shake) {
    const std::int32_t first = thick_ / 2;
    const std::int32_t last = end - thick_ / 2;
    std::vector<std::int32_t> lines{first};

    for (std::int32_t line = 1; line < count; ++line) {
        lines.push_back(first + (last - first) * line / count + random_.between(-shake, shake));
    }

    lines.push_back(last);
    return lines;
}

void RoomsMap::lay_grid() {
    xs_ = spread(MAP_WIDTH, COLUMNS, 16);
    ys_ = spread(MAP_HEIGHT, ROWS, 9);
}

void RoomsMap::keep_room_open() {
    const std::int32_t wide = random_.between(4, 6);
    const std::int32_t left = random_.between(1, COLUMNS - wide - 1);
    const std::int32_t top = random_.pick({1, 1, 2});
    open_room_ = {left, top, left + wide, top + 3};

    for (std::int32_t column = left + 1; column < open_room_.right; ++column) {
        for (std::int32_t row = top + 1; row < open_room_.bottom; ++row) {
            closed_.insert({column, row});
        }
    }
}

void RoomsMap::build_great_hall() {
    const bool from_left = random_.chance(50);
    const std::int32_t near = from_left ? open_room_.left : open_room_.right;
    const std::int32_t far = from_left ? open_room_.right : open_room_.left;
    const std::int32_t step = from_left ? 1 : -1;
    WallPath path;

    if (random_.chance(50)) {  // up from the floor and over the top
        for (std::int32_t row = ROWS; row >= open_room_.top; --row) {
            path.push_back({near, row});
        }

        for (std::int32_t column = near + step; column != far + step; column += step) {
            path.push_back({column, open_room_.top});
        }

        path.push_back({far, open_room_.top + 1});
    } else {  // down from the roof and along the bottom
        for (std::int32_t row = 0; row <= open_room_.bottom; ++row) {
            path.push_back({near, row});
        }

        for (std::int32_t column = near + step; column != far; column += step) {
            path.push_back({column, open_room_.bottom});
        }
    }

    take_path(path);
}

void RoomsMap::build_cells() {
    constexpr std::int32_t TRIES_PER_CELL = 6;
    constexpr std::int32_t MOST = 2;
    const std::int32_t tries = random_.pick({0, 1, 1, 2}) * TRIES_PER_CELL;
    std::int32_t built = 0;

    for (std::int32_t attempt = 0; attempt < tries && built < MOST; ++attempt) {
        const std::int32_t wide = random_.pick({1, 2, 2});
        const std::int32_t left = random_.between(1, COLUMNS - wide - 1);
        const std::int32_t right = left + wide;
        const bool on_roof = random_.chance(60);
        const std::int32_t row = on_roof ? 1 : ROWS - 1;
        bool clear = true;

        for (std::int32_t column = left - 1; column <= right + 1; ++column) {
            for (const std::int32_t near : {row - 1, row, row + 1}) {
                clear = clear && !is_taken({column, near});
            }
        }

        const std::int32_t thick = thick_;

        // Too narrow a cell has no place for its door.
        if (!clear || x_of(right) - x_of(left) < 2 * thick + 64) {
            continue;
        }

        const std::int32_t edge = y_of(on_roof ? 0 : ROWS);
        const std::int32_t end = y_of(row);

        for (const std::int32_t column : {left, right}) {
            draw_bar({true, x_of(column), std::min(edge, end), std::max(edge, end), thick});
        }

        draw_bar({false, end, x_of(left), x_of(right), thick});
        const std::int32_t door = random_.between(40, 52);

        if (on_roof) {
            const std::int32_t x = random_.between(x_of(left) + thick + 6, x_of(right) - thick - 6 - door);
            canvas_.rect(x, end - thick, x + door, end + thick, Paint::AIR);
        } else {
            const std::int32_t x = x_of(random_.pick({left, right}));
            const std::int32_t y = edge - thick / 2 - random_.pick({0, 0, 18});
            canvas_.rect(x - thick, y - door, x + thick, y, Paint::AIR);
        }

        for (std::int32_t column = left; column <= right; ++column) {
            used_.insert({column, row});
        }

        ++built;
    }
}

void RoomsMap::build_masses() {
    constexpr std::int32_t TRIES_PER_MASS = 5;
    constexpr std::int32_t MOST = 2;
    const std::int32_t tries = random_.pick({0, 0, 1, 2}) * TRIES_PER_MASS;
    std::int32_t built = 0;

    for (std::int32_t attempt = 0; attempt < tries && built < MOST; ++attempt) {
        const std::int32_t column = random_.between(1, COLUMNS - 2);
        const bool on_floor = random_.chance(70);
        const std::int32_t deep = random_.pick({1, 1, 2});
        const std::int32_t first = on_floor ? ROWS - deep : 1;
        const std::int32_t last = on_floor ? ROWS - 1 : deep;
        bool clear = true;

        for (std::int32_t near = column - 1; near <= column + 2; ++near) {
            for (std::int32_t row = first - 1; row <= last + 1; ++row) {
                clear = clear && !is_taken({near, row});
            }
        }

        const std::int32_t left = x_of(column);
        const std::int32_t right = x_of(column + 1);
        const std::int32_t ground = on_floor ? MAP_HEIGHT - 6 : 1;

        if (!clear || !canvas_.is_filled(left, ground, right, ground + 5)) {
            continue;
        }

        const std::int32_t top = on_floor ? y_of(ROWS - deep) : 2;
        const std::int32_t bottom = on_floor ? MAP_HEIGHT - 2 : y_of(deep);
        canvas_.rect(left, top, right, bottom);
        const std::int32_t tall = random_.between(34, 46);
        const std::int32_t inward = random_.between(40, 62);
        const std::int32_t notch = random_.between(top + 14, bottom - tall - 30);
        const std::int32_t notch_left = random_.chance(50) ? left - 1 : right - inward;
        canvas_.rect(notch_left, notch, notch_left + inward + 1, notch + tall, Paint::AIR);

        if (random_.chance(50)) {  // one corner cut on the free end
            const std::int32_t end = on_floor ? top : bottom;
            const std::int32_t inside = on_floor ? 26 : -26;
            canvas_.polygon({{left - 1, end}, {left + 26, end}, {left - 1, end + inside}}, Paint::AIR);
        }

        for (std::int32_t row = first; row <= last; ++row) {
            used_.insert({column, row});
            used_.insert({column + 1, row});
        }

        ++built;
    }
}

std::int32_t RoomsMap::crowding(const WallPath& path) const {
    std::int32_t near = 0;

    for (std::size_t at = 1; at < path.size(); ++at) {
        const auto [column, row] = path[at];

        for (const Node node :
             {Node{column + 1, row}, Node{column - 1, row}, Node{column, row + 1}, Node{column, row - 1}}) {
            if (std::ranges::contains(path, node)) {
                continue;
            }

            if (used_.contains(node)) {
                near += 2;
            } else if (is_on_frame(node)) {
                ++near;
            }
        }
    }

    return near;
}

bool RoomsMap::is_held(Node node) const {
    const std::int32_t x = x_of(node.column);
    const std::int32_t y = y_of(node.row);
    // The frame must go on for a while to both sides of the crossing.
    const bool level = node.row == 0 || node.row == ROWS;
    const std::int32_t across = level ? 20 : 2;
    const std::int32_t down = level ? 2 : 20;
    return canvas_.is_filled(x - across, y - down, x + across, y + down);
}

WallPath RoomsMap::try_wall(const PlanShape& shape) {
    Node node;
    Node heading;

    if (!used_.empty() && random_.chance(40)) {
        node = *std::next(used_.begin(), static_cast<std::ptrdiff_t>(random_.next() % used_.size()));
        heading = random_.pick({Node{1, 0}, Node{-1, 0}, Node{0, 1}, Node{0, -1}});
    } else {
        const FrameSide side = pick_weighted<FrameSide>(random_, {{FrameSide::ROOF, shape.starts[0]},
                                                                  {FrameSide::FLOOR, shape.starts[1]},
                                                                  {FrameSide::LEFT, shape.starts[2]},
                                                                  {FrameSide::RIGHT, shape.starts[3]}});

        if (side == FrameSide::ROOF || side == FrameSide::FLOOR) {
            const bool roof = side == FrameSide::ROOF;
            node = {random_.between(1, COLUMNS - 1), roof ? 0 : ROWS};
            heading = {0, roof ? 1 : -1};
        } else {
            const bool left = side == FrameSide::LEFT;
            node = {left ? 0 : COLUMNS, random_.between(1, ROWS - 1)};
            heading = {left ? 1 : -1, 0};
        }

        if (!is_held(node)) {
            return {};  // an opening in the frame holds nothing up
        }
    }

    WallPath path{node};
    const std::int32_t legs = random_.pick({1, 2, 2, 2, 3});

    for (std::int32_t leg = 0; leg < legs; ++leg) {
        if (leg > 0) {
            const std::int32_t turn = random_.pick({1, -1});
            heading = {heading.row * turn, heading.column * turn};
        }

        const Stretch reach = heading.row != 0 ? shape.upright_steps : shape.level_steps;
        const std::int32_t steps = random_.between(reach.from, reach.to);

        for (std::int32_t step = 0; step < steps; ++step) {
            const Node next{path.back().column + heading.column, path.back().row + heading.row};

            if (is_on_frame(next) || is_taken(next) || std::ranges::contains(path, next)) {
                break;
            }

            path.push_back(next);
        }

        if (path.size() == 1) {
            return {};
        }
    }

    return path;
}

void RoomsMap::grow_walls() {
    constexpr std::int32_t MOST_WALLS = 40;
    constexpr std::int32_t TRIES_PER_WALL = 24;
    const PlanShape shape = shape_of(plan_);
    const auto goal = static_cast<std::size_t>(random_.between(shape.walls.from, shape.walls.to));

    for (std::int32_t wall = 0; wall < MOST_WALLS && used_.size() < goal; ++wall) {
        // The least crowded path wins; a longer one may be a little more so.
        WallPath best;
        std::int64_t best_crowding = 1;  // more than a wall of no length may have
        std::int64_t best_cost = 0;

        for (std::int32_t attempt = 0; attempt < TRIES_PER_WALL; ++attempt) {
            WallPath path = try_wall(shape);

            // Walls of one step only fill in the gaps later on.
            if (path.size() < 2 || (path.size() == 2 && used_.size() <= goal / 2)) {
                continue;
            }

            const auto length = static_cast<std::int64_t>(path.size());
            const std::int64_t crowded = crowding(path);
            const std::int64_t cost = 100 * crowded - 12 * length * length;

            if (best.empty() || cost * static_cast<std::int64_t>(best.size()) < best_cost * length) {
                best = std::move(path);
                best_crowding = crowded;
                best_cost = cost;
            }
        }

        if (10 * best_crowding <= 16 * static_cast<std::int64_t>(best.size())) {
            take_path(best);
        }
    }
}

void RoomsMap::take_path(const WallPath& path) {
    for (const Node node : path) {
        if (!is_on_frame(node)) {
            used_.insert(node);
        }
    }

    draw_path(path);
}

void RoomsMap::draw_path(const WallPath& path) {
    if (look_ == Look::MIXED) {
        thick_ = random_.pick({10, 12, 16, 20, 24});
    }

    const std::int32_t thick = thick_;
    std::vector<std::size_t> turns;
    std::size_t start = 0;

    while (start + 1 < path.size()) {
        const bool upright = path[start].column == path[start + 1].column;
        std::size_t end = start + 1;

        while (end + 1 < path.size() && (path[end + 1].column == path[end].column) == upright) {
            ++end;
        }

        const Node from = std::min(path[start], path[end]);
        const Node to = std::max(path[start], path[end]);

        if (upright) {
            draw_bar({true, x_of(from.column), y_of(from.row), y_of(to.row), thick});
        } else {
            draw_bar({false, y_of(from.row), x_of(from.column), x_of(to.column), thick});
        }

        if (end + 1 < path.size()) {
            turns.push_back(end);
        }

        start = end;
    }

    for (const std::size_t at : turns) {
        if (!random_.chance(slope_chance_)) {
            continue;
        }

        const Node corner = path[at];
        const std::int32_t across = path[at - 1].column + path[at + 1].column - 2 * corner.column;
        const std::int32_t down = path[at - 1].row + path[at + 1].row - 2 * corner.row;
        const std::int32_t x = x_of(corner.column);
        const std::int32_t y = y_of(corner.row);
        const std::int32_t size = random_.between(26, 44) + thick / 2;
        canvas_.polygon({{x, y}, {x + across * size, y}, {x, y + down * size}});
    }

    const Node last = path.back();
    const Node before = path[path.size() - 2];

    if (before.row == last.row && random_.chance(50)) {  // a lip where a floor ends
        const std::int32_t side = last.column > before.column ? 1 : -1;
        const std::int32_t tall = random_.between(14, 26);
        const std::int32_t edge = x_of(last.column) + side * (thick / 2);
        const std::int32_t y = y_of(last.row);
        canvas_.rect(edge, y - thick / 2 - tall, edge - side * 10, y);
    }
}

void RoomsMap::draw_bar(const Bar& bar) {
    const std::int32_t half = bar.thick / 2;
    const std::int32_t near = bar.at - half;
    const std::int32_t far = bar.at + half;
    const std::int32_t from = bar.from - half;
    const std::int32_t to = bar.to + half;
    bars_.push_back(bar);

    if (!bar.upright) {
        canvas_.rect(from, near, to, far);

        for (std::int32_t x = from + 24; look_ == Look::ROUGH && x < to - 20; x += 14) {
            canvas_.rect(x, far, x + 8, far + 3);
        }

        return;
    }

    if (look_ == Look::BEADS) {
        canvas_.rect(bar.at - bar.thick / 4, from, bar.at + bar.thick / 4, to);

        for (std::int32_t y = from; y < to - 6; y += 26) {
            canvas_.rect(near, y, far, y + 12);
        }

        canvas_.rect(near, to - 12, far, to);
        return;
    }

    canvas_.rect(near, from, far, to);

    for (std::int32_t y = from + 24; look_ == Look::ROUGH && y < to - 20; y += 14) {
        canvas_.rect(near - 3, y, far + 3, y + 8);
    }
}

// Something small and open standing free in the large room, as the
// best-known maps have.
void RoomsMap::add_island() {
    const Island island = pick_weighted<Island>(random_, {{Island::ROOM, 3},
                                                          {Island::CROSS, 3},
                                                          {Island::PAIR, 3},
                                                          {Island::RING, 2},
                                                          {Island::STAIRS, 3},
                                                          {Island::BAR, 3},
                                                          {Island::NONE, 2}});

    if (island == Island::NONE) {
        return;
    }

    const std::int32_t wide = random_.between(150, 210);
    const std::int32_t tall = random_.between(104, 140);
    const std::int32_t x = (x_of(open_room_.left) + x_of(open_room_.right) - wide) / 2 + random_.between(-24, 24);
    const std::int32_t y = (y_of(open_room_.top) + y_of(open_room_.bottom) - tall) / 2 + random_.between(-14, 14);

    if (canvas_.is_free(x - 80, y - 60, x + wide + 80, y + tall + 60)) {
        draw_island(island, {x, y, x + wide, y + tall});
    }
}

void RoomsMap::draw_island(Island island, const Box& box) {
    const std::int32_t thick = std::max(10, thick_ - 4);
    const auto [x, y, right, bottom] = box;
    const std::int32_t wide = right - x;
    const std::int32_t tall = bottom - y;
    const std::int32_t middle_x = x + wide / 2;
    const std::int32_t middle_y = y + tall / 2;

    switch (island) {
    case Island::ROOM:
    case Island::RING:
        draw_island_room(box, island == Island::RING);
        return;
    case Island::CROSS:
        canvas_.rect(x, middle_y - thick / 2, right, middle_y + thick / 2);
        canvas_.rect(middle_x - thick / 2, y, middle_x + thick / 2, bottom);
        canvas_.rect(x, middle_y - 22, x + 9, middle_y);
        canvas_.rect(right - 9, middle_y - 22, right, middle_y);
        return;
    case Island::STAIRS: {
        constexpr std::int32_t STEPS = 4;
        const bool up = random_.chance(50);

        for (std::int32_t step = 0; step < STEPS; ++step) {
            const std::int32_t left = x + step * wide / STEPS;
            const std::int32_t top = y + (up ? STEPS - 1 - step : step) * tall / STEPS;
            canvas_.rect(left, top, left + wide / STEPS + 1, top + tall / STEPS + thick);
        }

        return;
    }
    case Island::BAR:
        canvas_.rect(x - 40, middle_y, right + 40, middle_y + thick);
        canvas_.rect(x - 40, middle_y - 20, x - 31, middle_y + 2);
        canvas_.rect(right + 31, middle_y - 20, right + 40, middle_y + 2);

        for (const std::int32_t left : {x + 20, right - 70}) {
            canvas_.rect(left + 20, middle_y + thick - 2, left + 28, middle_y + thick + 28);
            canvas_.rect(left - 6, middle_y + thick + 26, left + 54, middle_y + thick + 34);
        }

        return;
    default:
        break;
    }

    // A pair of shelves, each with its back to the other.
    canvas_.rect(x, y, x + wide * 2 / 3, y + thick);
    canvas_.rect(x + wide / 3, bottom - thick, right, bottom);
    canvas_.rect(x, y, x + thick, y + 30);
    canvas_.rect(right - thick, bottom - 30, right, bottom);
}

void RoomsMap::draw_island_room(const Box& box, bool ring) {
    const std::int32_t thick = std::max(10, thick_ - 4);
    const auto [x, y, right, bottom] = box;
    canvas_.rect(x, y, right, y + thick);
    canvas_.rect(x, bottom - thick, right, bottom);
    const bool open_left = random_.chance(50);
    const std::int32_t back = open_left ? right - thick : x;
    const std::int32_t front = open_left ? x : right - thick;
    canvas_.rect(back, y, back + thick, bottom);

    if (ring) {
        canvas_.rect(front, y, front + thick, bottom);
        const std::int32_t door = random_.between(40, 54);
        const std::int32_t tall = bottom - y;
        canvas_.rect(front - 1, y + (tall - door) / 2, front + thick + 1, y + (tall + door) / 2, Paint::AIR);
    } else {
        canvas_.rect(front, bottom - thick - 16, front + thick, bottom);
    }

    const std::int32_t middle = (x + right) / 2;
    const std::int32_t under = y + thick;
    canvas_.rect(middle - 4, under, middle + 4, under + 20);
    canvas_.rect(middle - 28, under + 18, middle + 28, under + 26);
    const std::int32_t grip = open_left ? back - 12 : back + thick;
    canvas_.rect(grip, under + 16, grip + 12, under + 30);
    canvas_.rect(grip, under + 46, grip + 12, under + 60);
}

void RoomsMap::furnish() {
    cut_floor_holes();
    const std::int32_t frame = frame_thick_;
    const std::int32_t lip = look_ == Look::ROUGH ? 3 : 0;
    const std::int32_t first = x_of(0);
    const std::int32_t last = x_of(COLUMNS);
    furnish_floor(y_of(ROWS) - frame / 2, first + frame, last - frame);
    furnish_ceiling(y_of(0) + frame / 2, first + frame, last - frame);

    for (const Bar& bar : bars_) {
        if (!bar.upright) {
            furnish_floor(bar.at - bar.thick / 2, bar.from + bar.thick, bar.to - bar.thick);
            furnish_ceiling(bar.at + bar.thick / 2 + lip, bar.from + bar.thick, bar.to - bar.thick);
        }
    }

    furnish_wall(frame, 1, frame + 30, MAP_HEIGHT - frame - 40);
    furnish_wall(MAP_WIDTH - frame, -1, frame + 30, MAP_HEIGHT - frame - 40);

    for (const Bar& bar : bars_) {
        if (bar.upright) {
            furnish_wall(bar.at + bar.thick / 2 + lip, 1, bar.from + 30, bar.to - 20);
            furnish_wall(bar.at - bar.thick / 2 - lip, -1, bar.from + 30, bar.to - 20);
        }
    }
}

void RoomsMap::cut_floor_holes() {
    enum class Mark : std::uint8_t {
        POSTS,
        RAMPS,
        NOTHING
    };
    constexpr std::int32_t TRIES_PER_HOLE = 4;
    constexpr std::int32_t MOST = 3;
    const std::int32_t top = MAP_HEIGHT - frame_thick_;
    const std::int32_t tries = random_.pick({1, 1, 2, 3}) * TRIES_PER_HOLE;
    std::int32_t cut = 0;

    for (std::int32_t attempt = 0; attempt < tries && cut < MOST; ++attempt) {
        const std::int32_t size = floor_hole_width(random_);
        const std::int32_t left = random_.between(60, MAP_WIDTH - 60 - size);
        const std::int32_t right = left + size;

        if (!canvas_.is_free(left - 50, top - 90, right + 50, top - 1) ||
            !canvas_.is_filled(left - 30, top + 1, right + 30, MAP_HEIGHT)) {
            continue;
        }

        canvas_.rect(left, top, right, MAP_HEIGHT, Paint::AIR);
        ++cut;

        switch (random_.pick({Mark::POSTS, Mark::RAMPS, Mark::NOTHING})) {
        case Mark::POSTS:
            canvas_.rect(left - 7, top - 30, left, top + 2);
            canvas_.rect(right, top - 30, right + 7, top + 2);
            break;
        case Mark::RAMPS:
            canvas_.polygon({{left - 60, top + 1}, {left - 1, top - 26}, {left - 1, top + 1}});
            canvas_.polygon({{right + 60, top + 1}, {right, top - 26}, {right, top + 1}});
            break;
        default:  // Mark::NOTHING
            break;
        }
    }
}

void RoomsMap::furnish_floor(std::int32_t y, std::int32_t from, std::int32_t to) {
    std::int32_t x = from + random_.between(8, 50);

    while (x < to - 30) {
        const FloorPiece piece = pick_weighted(random_, floor_pieces_);
        const SizeRange size = size_of(piece);
        const std::int32_t wide = random_.between(size.wide.from, size.wide.to);
        const std::int32_t tall = random_.between(size.tall.from, size.tall.to);

        if (piece != FloorPiece::NONE && x + wide < to &&
            canvas_.is_free(x - 24, y - tall - 40, x + wide + 24, y - 1) &&
            canvas_.is_filled(x, y + 1, x + wide, y + 6)) {
            draw_floor_piece(piece, {x, y - tall, x + wide, y});
        }

        x += wide + gap(44, 120);
    }
}

void RoomsMap::draw_floor_piece(FloorPiece piece, const Box& box) {
    const auto [x, top, right, y] = box;
    const std::int32_t middle = (right - x) / 2 + x;

    switch (piece) {
    case FloorPiece::STEP:
        draw_step(box);
        break;
    case FloorPiece::TABLE:  // shelter for a worm underneath
        canvas_.rect(x, top, right, top + 8);
        canvas_.rect(middle - 4, top, middle + 4, y + 2);

        if (random_.chance(50)) {
            canvas_.rect(x, top, x + 7, top + 16);
        }

        break;
    case FloorPiece::RAMP:
        canvas_.polygon({{x, y + 1}, {random_.chance(50) ? x : right, top}, {right, y + 1}});
        break;
    case FloorPiece::CABIN:
        draw_cabin(box);
        break;
    default:  // a block or a post
        canvas_.rect(x, top, right, y + 2);
        break;
    }
}

void RoomsMap::draw_step(const Box& box) {
    canvas_.rect(box.left, box.bottom - 14, box.right, box.bottom + 2);
    const std::int32_t middle = (box.right - box.left) / 2 + box.left;
    const bool left = random_.chance(50);
    canvas_.rect(left ? box.left : middle, box.bottom - 30, left ? middle : box.right, box.bottom);
}

void RoomsMap::draw_cabin(const Box& box) {
    canvas_.rect(box.left, box.top, box.right, box.bottom + 2);
    const std::int32_t room = random_.chance(50) ? box.left - 1 : box.left + 9;
    canvas_.rect(room, box.top + 10, room + box.right - box.left - 8, box.bottom, Paint::AIR);
}

void RoomsMap::furnish_ceiling(std::int32_t y, std::int32_t from, std::int32_t to) {
    std::int32_t x = from + random_.between(20, 90);

    while (x < to - 50) {
        const CeilingPiece piece = pick_weighted(random_, ceiling_pieces_);
        const SizeRange size = size_of(piece);
        const std::int32_t wide =
            random_.between(size.wide.from, size.wide.to) * (piece == CeilingPiece::TEETH ? TOOTH : 1);
        const std::int32_t drop = random_.between(size.tall.from, size.tall.to);

        if (piece != CeilingPiece::NONE && x + wide < to &&
            canvas_.is_free(x - 30, y + 1, x + wide + 30, y + drop + 56) &&
            canvas_.is_filled(x, y - 8, x + wide, y - 4)) {
            draw_ceiling_piece(piece, {x, y, x + wide, y + drop});
        }

        x += wide + gap(60, 170);
    }
}

void RoomsMap::draw_ceiling_piece(CeilingPiece piece, const Box& box) {
    const auto [x, y, right, low] = box;

    switch (piece) {
    case CeilingPiece::HANGER:
        draw_hanger(box);
        break;
    case CeilingPiece::HOOK:
        draw_hook(box);
        break;
    case CeilingPiece::TEETH:
        for (std::int32_t tooth = x; tooth < right; tooth += TOOTH) {
            canvas_.polygon({{tooth, y - 3}, {tooth + 16, y - 3}, {tooth + 8, low}});
        }

        break;
    default:  // a block
        canvas_.rect(x, y - 5, right, low);
        break;
    }
}

void RoomsMap::draw_hanger(const Box& box) {
    const auto [x, y, right, low] = box;
    const std::int32_t middle = x + (right - x) / 2;
    canvas_.rect(middle - 5, y - 5, middle + 5, low + 2);
    canvas_.rect(x, low, right, low + 8);

    for (const std::int32_t end : {x, right - 7}) {
        if (random_.chance(60)) {
            canvas_.rect(end, low - 10, end + 7, low + 2);
        }
    }
}

void RoomsMap::draw_hook(const Box& box) {
    const auto [x, y, right, low] = box;
    const bool left = random_.chance(50);
    const std::int32_t stem = left ? x : right - 9;
    const std::int32_t tip = left ? right - 7 : x;
    canvas_.rect(stem, y - 5, stem + 9, low);
    canvas_.rect(x, low - 8, right, low);
    canvas_.rect(tip, low - 20, tip + 7, low);
}

void RoomsMap::furnish_wall(std::int32_t x, std::int32_t side, std::int32_t from, std::int32_t to) {
    const auto out = [&](std::int32_t distance) { return x + side * distance; };
    std::int32_t y = from + random_.between(0, 40);

    while (y < to - 20) {
        const WallPiece piece = pick_weighted(random_, wall_pieces_);
        const std::int32_t step = random_.between(26, 34);
        const std::int32_t grips = random_.between(2, 4);
        const std::int32_t wide = piece == WallPiece::GRIPS ? random_.between(12, 18) : random_.between(34, 60);
        std::int32_t tall = 24;

        if (piece == WallPiece::GRIPS) {
            tall = step * (grips - 1) + 14;
        } else if (piece == WallPiece::POCKET) {
            tall = random_.between(50, 64);
        }

        if (piece == WallPiece::NONE || y + tall >= to ||
            !canvas_.is_free(out(1), y - 30, out(wide + 44), y + tall + 36) ||
            !canvas_.is_filled(out(-5), y, out(-2), y + tall)) {
            y += 24;
            continue;
        }

        if (piece == WallPiece::GRIPS) {
            for (std::int32_t grip = y; grip < y + tall; grip += step) {
                canvas_.rect(out(-5), grip, out(wide), grip + 14);
            }
        } else if (piece == WallPiece::POCKET) {  // a small shelter, open to the middle
            canvas_.rect(out(-5), y, out(wide), y + 9);
            canvas_.rect(out(-5), y + tall - 9, out(wide), y + tall);
            canvas_.rect(out(wide - 8), y + tall - 22, out(wide), y + tall);
        } else {
            canvas_.rect(out(-5), y + 14, out(wide), y + 22);
            canvas_.rect(out(wide - 7), y + (random_.chance(60) ? 0 : 14), out(wide), y + 24);
        }

        y += tall + gap(50, 110);
    }
}

}  // namespace

Mask draw_rooms_map(math::RandomSource random) { return RoomsMap(random).draw(); }

}  // namespace wh::map_generator
