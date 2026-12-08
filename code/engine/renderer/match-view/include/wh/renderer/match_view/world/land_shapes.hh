// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's cut shapes, as the landscape builds them: for each
// type, the exact mask with its 5-pixel clear border, as wh-sim keeps it
// (MatchSetup::landscape_cuts), and the mask grown from it, every set pixel
// stamping the 11 by 11 square around it, which draws the cut's rim.
#pragma once

#include <wh/renderer/match_view/world/land_art.hh>
#include <wh/sim/state/match_setup.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace wh::renderer::match_view {

class LandShapes {
public:
    explicit LandShapes(std::span<const std::optional<sim::CollisionShape>> cuts);

    // The shape of `type`, or nothing for one the game data did not give.
    // It points into this object.
    [[nodiscard]] std::optional<LandShape> shape(std::size_t type) const;

private:
    struct Owned {
        BitPicture exact;
        BitPicture grown;
        std::int32_t hot_x = 0;
        std::int32_t hot_y = 0;
    };

    std::vector<std::optional<Owned>> shapes_;
};

}  // namespace wh::renderer::match_view
