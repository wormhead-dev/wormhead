// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/world/land_shapes.hh>

#include <utility>

namespace wh::renderer::match_view {

namespace {

// A cut's rim: every set pixel stamps the square from 5 before it to 5 after
// it, both ways, clipped to the picture.
constexpr std::int32_t RIM_REACH = 5;
constexpr std::uint32_t BITS_A_BYTE = 8;

bool mask_at(const sim::CollisionMask& mask, std::int32_t x, std::int32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * mask.stride) + (static_cast<std::size_t>(x) / BITS_A_BYTE);
    return ((mask.rows.at(at) >> (static_cast<std::uint32_t>(x) % BITS_A_BYTE)) & 1U) != 0;
}

}  // namespace

LandShapes::LandShapes(std::span<const std::optional<sim::CollisionShape>> cuts) {
    shapes_.reserve(cuts.size());

    for (const std::optional<sim::CollisionShape>& cut : cuts) {
        if (!cut) {
            shapes_.emplace_back();
            continue;
        }

        const sim::CollisionMask& mask = cut->mask;
        Owned owned{.exact = BitPicture(mask.width, mask.height),
                    .grown = BitPicture(mask.width, mask.height),
                    .hot_x = cut->hot_x,
                    .hot_y = cut->hot_y};
        const BitPlane exact = owned.exact.plane();
        const BitPlane grown = owned.grown.plane();
        for (std::int32_t y = 0; y < mask.height; ++y) {
            for (std::int32_t x = 0; x < mask.width; ++x) {
                if (!mask_at(mask, x, y)) {
                    continue;
                }

                exact.set(x, y, true);

                // Wh-sim's 5-pixel border keeps the square inside, and a shape
                // without one is clipped.
                for (std::int32_t dy = -RIM_REACH; dy <= RIM_REACH; ++dy) {
                    for (std::int32_t dx = -RIM_REACH; dx <= RIM_REACH; ++dx) {
                        if (x + dx >= 0 && x + dx < mask.width && y + dy >= 0 && y + dy < mask.height) {
                            grown.set(x + dx, y + dy, true);
                        }
                    }
                }
            }
        }

        shapes_.emplace_back(std::move(owned));
    }
}

std::optional<LandShape> LandShapes::shape(std::size_t type) const {
    if (type >= shapes_.size() || !shapes_[type]) {
        return std::nullopt;
    }

    const Owned& owned = shapes_[type].value();
    return LandShape{.exact = owned.exact.mask(),
                     .grown = owned.grown.mask(),
                     .width = owned.exact.width(),
                     .height = owned.exact.height(),
                     .hot_x = owned.hot_x,
                     .hot_y = owned.hot_y};
}

}  // namespace wh::renderer::match_view
