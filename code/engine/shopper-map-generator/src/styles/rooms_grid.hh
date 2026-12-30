// SPDX-License-Identifier: GPL-3.0-or-later
// The uneven grid the walls of a Rooms map follow, and which of its crossings
// are taken.
#pragma once

#include <drawing/canvas.hh>

#include <wh/math/random_source.hh>

#include <compare>
#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

namespace wh::shopper_map_generator {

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

class RoomsGrid {
public:
    static constexpr std::int32_t COLUMNS = 16;
    static constexpr std::int32_t ROWS = 6;

    // The outermost lines run along the middle of a frame of that thickness.
    RoomsGrid(math::RandomSource& random, std::int32_t thick);

    [[nodiscard]] static constexpr bool is_on_frame(Node node) {
        return node.column == 0 || node.column == COLUMNS || node.row == 0 || node.row == ROWS;
    }

    [[nodiscard]] std::int32_t x_of(std::int32_t column) const { return xs_[static_cast<std::size_t>(column)]; }

    [[nodiscard]] std::int32_t y_of(std::int32_t row) const { return ys_[static_cast<std::size_t>(row)]; }

    // One large room no wall may enter, for swinging about. In crossings.
    [[nodiscard]] const Box& open_room() const { return open_room_; }

    void take(Node node) { used_.insert(node); }

    // The crossings with a wall on them.
    [[nodiscard]] const std::set<Node>& used() const { return used_; }

    // By a wall or by the open room.
    [[nodiscard]] bool is_taken(Node node) const { return used_.contains(node) || closed_.contains(node); }

    // How many walls already stand next to a path. Fewer is better.
    [[nodiscard]] std::int32_t crowding(const WallPath& path) const;

private:
    void keep_room_open(math::RandomSource& random);

    std::vector<std::int32_t> xs_;
    std::vector<std::int32_t> ys_;
    Box open_room_;
    std::set<Node> closed_;
    std::set<Node> used_;
};

}  // namespace wh::shopper_map_generator
