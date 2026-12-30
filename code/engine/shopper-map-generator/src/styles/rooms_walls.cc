// SPDX-License-Identifier: GPL-3.0-or-later
// Grows the walls where they crowd each other least. The numbers are the
// spread of their sizes, in pixels.
#include <styles/rooms_walls.hh>

#include <drawing/canvas.hh>
#include <drawing/openings.hh>
#include <drawing/weighted.hh>
#include <styles/rooms_grid.hh>
#include <styles/rooms_taste.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

namespace wh::shopper_map_generator {

namespace {

enum class FrameSide : std::uint8_t {
    ROOF,
    FLOOR,
    LEFT,
    RIGHT
};

}  // namespace

struct RoomsWalls::PlanShape {
    Stretch walls;          // how many crossings the walls take
    Stretch level_steps;    // how far a level stretch of a wall goes
    Stretch upright_steps;  // and an upright one
    std::array<std::uint32_t, 4> starts{};  // how often a wall starts at each side of the frame
};

RoomsWalls::PlanShape RoomsWalls::shape_of(RoomsPlan plan) {
    switch (plan) {
    case RoomsPlan::GREAT_HALL:
        return {{24, 34}, {1, 4}, {1, 3}, {4, 3, 2, 2}};
    case RoomsPlan::HALLS:
        return {{28, 38}, {3, 6}, {1, 1}, {2, 1, 4, 4}};
    case RoomsPlan::MAZE:
        return {{38, 46}, {1, 3}, {1, 2}, {4, 4, 2, 2}};
    default:  // RoomsPlan::SHAFTS
        break;
    }

    return {{26, 36}, {1, 2}, {3, 5}, {5, 5, 1, 1}};
}

void RoomsWalls::build() {
    if (taste_.plan == RoomsPlan::GREAT_HALL) {
        build_great_hall();
    }

    build_cells();
    build_masses();
    grow_walls();
}

void RoomsWalls::build_great_hall() {
    const Box& room = grid_.open_room();
    const bool from_left = random_.chance(50);
    const std::int32_t near = from_left ? room.left : room.right;
    const std::int32_t far = from_left ? room.right : room.left;
    const std::int32_t step = from_left ? 1 : -1;
    WallPath path;

    if (random_.chance(50)) {  // up from the floor and over the top
        for (std::int32_t row = RoomsGrid::ROWS; row >= room.top; --row) {
            path.push_back({near, row});
        }

        for (std::int32_t column = near + step; column != far + step; column += step) {
            path.push_back({column, room.top});
        }

        path.push_back({far, room.top + 1});
    } else {  // down from the roof and along the bottom
        for (std::int32_t row = 0; row <= room.bottom; ++row) {
            path.push_back({near, row});
        }

        for (std::int32_t column = near + step; column != far; column += step) {
            path.push_back({column, room.bottom});
        }
    }

    take_path(path);
}

void RoomsWalls::build_cells() {
    constexpr std::int32_t TRIES_PER_CELL = 6;
    constexpr std::int32_t MOST = 2;
    const std::int32_t tries = random_.pick({0, 1, 1, 2}) * TRIES_PER_CELL;
    std::int32_t built = 0;

    for (std::int32_t attempt = 0; attempt < tries && built < MOST; ++attempt) {
        const std::int32_t wide = random_.pick({1, 2, 2});
        const std::int32_t left = random_.between(1, RoomsGrid::COLUMNS - wide - 1);
        const std::int32_t right = left + wide;
        const bool on_roof = random_.chance(60);
        const std::int32_t row = on_roof ? 1 : RoomsGrid::ROWS - 1;
        bool clear = true;

        for (std::int32_t column = left - 1; column <= right + 1; ++column) {
            for (const std::int32_t near : {row - 1, row, row + 1}) {
                clear = clear && !grid_.is_taken({column, near});
            }
        }

        const std::int32_t thick = thick_;

        // Too narrow a cell has no place for its door.
        if (!clear || grid_.x_of(right) - grid_.x_of(left) < 2 * thick + 64) {
            continue;
        }

        const std::int32_t edge = grid_.y_of(on_roof ? 0 : RoomsGrid::ROWS);
        const std::int32_t end = grid_.y_of(row);

        for (const std::int32_t column : {left, right}) {
            draw_bar({true, grid_.x_of(column), std::min(edge, end), std::max(edge, end), thick});
        }

        draw_bar({false, end, grid_.x_of(left), grid_.x_of(right), thick});
        const std::int32_t door = random_.between(40, 52);

        if (on_roof) {
            const std::int32_t x = random_.between(grid_.x_of(left) + thick + 6, grid_.x_of(right) - thick - 6 - door);
            canvas_.rect(x, end - thick, x + door, end + thick, Paint::AIR);
        } else {
            const std::int32_t x = grid_.x_of(random_.pick({left, right}));
            const std::int32_t y = edge - thick / 2 - random_.pick({0, 0, 18});
            canvas_.rect(x - thick, y - door, x + thick, y, Paint::AIR);
        }

        for (std::int32_t column = left; column <= right; ++column) {
            grid_.take({column, row});
        }

        ++built;
    }
}

void RoomsWalls::build_masses() {
    constexpr std::int32_t TRIES_PER_MASS = 5;
    constexpr std::int32_t MOST = 2;
    const std::int32_t tries = random_.pick({0, 0, 1, 2}) * TRIES_PER_MASS;
    std::int32_t built = 0;

    for (std::int32_t attempt = 0; attempt < tries && built < MOST; ++attempt) {
        const std::int32_t column = random_.between(1, RoomsGrid::COLUMNS - 2);
        const bool on_floor = random_.chance(70);
        const std::int32_t deep = random_.pick({1, 1, 2});
        const std::int32_t first = on_floor ? RoomsGrid::ROWS - deep : 1;
        const std::int32_t last = on_floor ? RoomsGrid::ROWS - 1 : deep;
        bool clear = true;

        for (std::int32_t near = column - 1; near <= column + 2; ++near) {
            for (std::int32_t row = first - 1; row <= last + 1; ++row) {
                clear = clear && !grid_.is_taken({near, row});
            }
        }

        const std::int32_t left = grid_.x_of(column);
        const std::int32_t right = grid_.x_of(column + 1);
        const std::int32_t ground = on_floor ? MAP_HEIGHT - 6 : 1;

        if (!clear || !canvas_.is_filled(left, ground, right, ground + 5)) {
            continue;
        }

        const std::int32_t top = on_floor ? grid_.y_of(RoomsGrid::ROWS - deep) : 2;
        const std::int32_t bottom = on_floor ? MAP_HEIGHT - 2 : grid_.y_of(deep);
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
            grid_.take({column, row});
            grid_.take({column + 1, row});
        }

        ++built;
    }
}

bool RoomsWalls::is_held(Node node) const {
    const std::int32_t x = grid_.x_of(node.column);
    const std::int32_t y = grid_.y_of(node.row);
    const bool level = node.row == 0 || node.row == RoomsGrid::ROWS;
    const std::int32_t across = level ? 20 : 2;
    const std::int32_t down = level ? 2 : 20;
    return canvas_.is_filled(x - across, y - down, x + across, y + down);
}

WallPath RoomsWalls::try_wall(const PlanShape& shape) {
    Node node;
    Node heading;

    if (!grid_.used().empty() && random_.chance(40)) {
        node = *std::next(grid_.used().begin(), static_cast<std::ptrdiff_t>(random_.next() % grid_.used().size()));
        heading = random_.pick({Node{1, 0}, Node{-1, 0}, Node{0, 1}, Node{0, -1}});
    } else {
        const FrameSide side = pick_weighted<FrameSide>(random_, {{FrameSide::ROOF, shape.starts[0]},
                                                                  {FrameSide::FLOOR, shape.starts[1]},
                                                                  {FrameSide::LEFT, shape.starts[2]},
                                                                  {FrameSide::RIGHT, shape.starts[3]}});

        if (side == FrameSide::ROOF || side == FrameSide::FLOOR) {
            const bool roof = side == FrameSide::ROOF;
            node = {random_.between(1, RoomsGrid::COLUMNS - 1), roof ? 0 : RoomsGrid::ROWS};
            heading = {0, roof ? 1 : -1};
        } else {
            const bool left = side == FrameSide::LEFT;
            node = {left ? 0 : RoomsGrid::COLUMNS, random_.between(1, RoomsGrid::ROWS - 1)};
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

            if (RoomsGrid::is_on_frame(next) || grid_.is_taken(next) || std::ranges::contains(path, next)) {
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

void RoomsWalls::grow_walls() {
    constexpr std::int32_t MOST_WALLS = 40;
    constexpr std::int32_t TRIES_PER_WALL = 24;
    const PlanShape shape = shape_of(taste_.plan);
    const auto goal = static_cast<std::size_t>(random_.between(shape.walls.from, shape.walls.to));

    for (std::int32_t wall = 0; wall < MOST_WALLS && grid_.used().size() < goal; ++wall) {
        // The least crowded path wins; a longer one may be a little more so.
        WallPath best;
        std::int64_t best_crowding = 1;  // more than a wall of no length may have
        std::int64_t best_cost = 0;

        for (std::int32_t attempt = 0; attempt < TRIES_PER_WALL; ++attempt) {
            WallPath path = try_wall(shape);

            // Walls of one step only fill in the gaps later on.
            if (path.size() < 2 || (path.size() == 2 && grid_.used().size() <= goal / 2)) {
                continue;
            }

            const auto length = static_cast<std::int64_t>(path.size());
            const std::int64_t crowded = grid_.crowding(path);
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

void RoomsWalls::take_path(const WallPath& path) {
    for (const Node node : path) {
        if (!RoomsGrid::is_on_frame(node)) {
            grid_.take(node);
        }
    }

    draw_path(path);
}

void RoomsWalls::draw_path(const WallPath& path) {
    if (taste_.look == WallLook::MIXED) {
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
            draw_bar({true, grid_.x_of(from.column), grid_.y_of(from.row), grid_.y_of(to.row), thick});
        } else {
            draw_bar({false, grid_.y_of(from.row), grid_.x_of(from.column), grid_.x_of(to.column), thick});
        }

        if (end + 1 < path.size()) {
            turns.push_back(end);
        }

        start = end;
    }

    for (const std::size_t at : turns) {
        if (!random_.chance(taste_.slope_chance)) {
            continue;
        }

        const Node corner = path[at];
        const std::int32_t across = path[at - 1].column + path[at + 1].column - 2 * corner.column;
        const std::int32_t down = path[at - 1].row + path[at + 1].row - 2 * corner.row;
        const std::int32_t x = grid_.x_of(corner.column);
        const std::int32_t y = grid_.y_of(corner.row);
        const std::int32_t size = random_.between(26, 44) + thick / 2;
        canvas_.polygon({{x, y}, {x + across * size, y}, {x, y + down * size}});
    }

    const Node last = path.back();
    const Node before = path[path.size() - 2];

    if (before.row == last.row && random_.chance(50)) {  // a lip where a floor ends
        const std::int32_t side = last.column > before.column ? 1 : -1;
        const std::int32_t tall = random_.between(14, 26);
        const std::int32_t edge = grid_.x_of(last.column) + side * (thick / 2);
        const std::int32_t y = grid_.y_of(last.row);
        canvas_.rect(edge, y - thick / 2 - tall, edge - side * 10, y);
    }
}

void RoomsWalls::draw_bar(const Bar& bar) {
    const std::int32_t half = bar.thick / 2;
    const std::int32_t near = bar.at - half;
    const std::int32_t far = bar.at + half;
    const std::int32_t from = bar.from - half;
    const std::int32_t to = bar.to + half;
    bars_.push_back(bar);

    if (!bar.upright) {
        canvas_.rect(from, near, to, far);

        for (std::int32_t x = from + 24; taste_.look == WallLook::ROUGH && x < to - 20; x += 14) {
            canvas_.rect(x, far, x + 8, far + 3);
        }

        return;
    }

    if (taste_.look == WallLook::BEADS) {
        canvas_.rect(bar.at - bar.thick / 4, from, bar.at + bar.thick / 4, to);

        for (std::int32_t y = from; y < to - 6; y += 26) {
            canvas_.rect(near, y, far, y + 12);
        }

        canvas_.rect(near, to - 12, far, to);
        return;
    }

    canvas_.rect(near, from, far, to);

    for (std::int32_t y = from + 24; taste_.look == WallLook::ROUGH && y < to - 20; y += 14) {
        canvas_.rect(near - 3, y, far + 3, y + 8);
    }
}

}  // namespace wh::shopper_map_generator
