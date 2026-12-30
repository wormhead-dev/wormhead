// SPDX-License-Identifier: GPL-3.0-or-later
// What a player can use of a land: where a box as large as a worm or a crate
// fits, and which of those places hang together.
#pragma once

#include <drawing/mask.hh>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::shopper_map_generator {

struct BoxSize {
    std::int32_t width = 0;
    std::int32_t height = 0;
};

// The boxes the game needs clear to place a worm and a crate.
inline constexpr BoxSize WORM_BOX{.width = 9, .height = 16};
inline constexpr BoxSize CRATE_BOX{.width = 24, .height = 29};

// The land with every gap closed that is too narrow for a worm.
[[nodiscard]] Mask close_narrow_gaps(const Mask& land);

// Yes at (x, y) where a box with its top left corner there touches no land.
[[nodiscard]] Mask places_for(const Mask& land, BoxSize box);

enum class Neighbours : std::uint8_t {
    SIDES,
    SIDES_AND_CORNERS,
};

// The pieces a mask falls into, numbered from 1 in the order they are met; 0 is
// no piece.
class Regions {
public:
    Regions(const Mask& mask, Neighbours neighbours);

    [[nodiscard]] std::uint32_t at(std::int32_t x, std::int32_t y) const {
        return labels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)];
    }

    [[nodiscard]] std::uint32_t count() const { return count_; }

private:
    std::int32_t width_;
    std::uint32_t count_ = 0;
    std::vector<std::uint32_t> labels_;
};

// Fills the small places a worm would fit in but could not leave. Larger ones
// stay, for the style's bounds to refuse the map.
[[nodiscard]] Mask fill_pockets(const Mask& land);

}  // namespace wh::shopper_map_generator
