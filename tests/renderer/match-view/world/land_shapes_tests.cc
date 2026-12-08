// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::LandShapes: wh-sim's exact cut masks and the rims
// grown from them, every set pixel stamping the 11 by 11 square around it.
#include <wh/renderer/match_view/world/land_shapes.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace {

wh::sim::CollisionShape shape_with(std::int32_t width, std::int32_t height, std::int32_t x, std::int32_t y) {
    wh::sim::CollisionShape shape{};
    shape.hot_x = 1;
    shape.hot_y = 2;
    shape.mask = {.width = width,
                  .height = height,
                  .stride = 4,
                  .rows = std::vector<std::uint8_t>(static_cast<std::size_t>(4 * height), 0)};
    shape.mask.rows[(static_cast<std::size_t>(y) * 4) + (static_cast<std::size_t>(x) / 8)] =
        static_cast<std::uint8_t>(1U << (static_cast<std::uint32_t>(x) % 8));
    return shape;
}

}  // namespace

TEST_CASE("a cut's rim grows 5 pixels each way, clipped to its picture", "[world][land]") {
    std::array<std::optional<wh::sim::CollisionShape>, 3> cuts{};
    cuts[1] = shape_with(13, 13, 6, 6);  // a border of 6: the rim fits
    cuts[2] = shape_with(4, 4, 0, 3);    // no border: the rim is clipped
    const wh::renderer::match_view::LandShapes shapes(cuts);
    CHECK_FALSE(shapes.shape(0).has_value());
    CHECK_FALSE(shapes.shape(7).has_value());
    const auto centred = shapes.shape(1).value();
    CHECK(centred.width == 13);
    CHECK(centred.hot_y == 2);
    CHECK(centred.exact.at(6, 6));
    CHECK_FALSE(centred.exact.at(7, 6));
    CHECK(centred.grown.value().at(1, 11));
    CHECK_FALSE(centred.grown.value().at(0, 6));
    CHECK_FALSE(centred.grown.value().at(12, 12));
    const auto corner = shapes.shape(2).value();
    CHECK(corner.grown.value().at(3, 0));
    CHECK(corner.grown.value().at(0, 3));
}
