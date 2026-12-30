// SPDX-License-Identifier: GPL-3.0-or-later
// Lays the grid's lines and finds the open room's place on it.
#include <styles/rooms_grid.hh>

#include <drawing/canvas.hh>

#include <wh/math/random_source.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::shopper_map_generator {

namespace {

// Lines across a length, uneven so that rooms differ in size.
std::vector<std::int32_t> spread(math::RandomSource& random, std::int32_t thick, std::int32_t end, std::int32_t count,
                                 std::int32_t shake) {
    const std::int32_t first = thick / 2;
    const std::int32_t last = end - thick / 2;
    std::vector<std::int32_t> lines{first};

    for (std::int32_t line = 1; line < count; ++line) {
        lines.push_back(first + (last - first) * line / count + random.between(-shake, shake));
    }

    lines.push_back(last);
    return lines;
}

}  // namespace

RoomsGrid::RoomsGrid(math::RandomSource& random, std::int32_t thick)
    : xs_(spread(random, thick, MAP_WIDTH, COLUMNS, 16))
    , ys_(spread(random, thick, MAP_HEIGHT, ROWS, 9)) {
    keep_room_open(random);
}

void RoomsGrid::keep_room_open(math::RandomSource& random) {
    const std::int32_t wide = random.between(4, 6);
    const std::int32_t left = random.between(1, COLUMNS - wide - 1);
    const std::int32_t top = random.pick({1, 1, 2});
    open_room_ = {left, top, left + wide, top + 3};

    for (std::int32_t column = left + 1; column < open_room_.right; ++column) {
        for (std::int32_t row = top + 1; row < open_room_.bottom; ++row) {
            closed_.insert({column, row});
        }
    }
}

std::int32_t RoomsGrid::crowding(const WallPath& path) const {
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

}  // namespace wh::shopper_map_generator
