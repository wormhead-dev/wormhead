// SPDX-License-Identifier: GPL-3.0-or-later
// The cursor's target images (setup/target_images.cc) and the aim
// arrows.
#include <wh/sim/setup/target_images.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

// A picture `width` by `height` whose pixel (x, y) is (x + y) % 3: every third
// pixel is 0.
ShapePicture picture(std::int32_t width, std::int32_t height) {
    ShapePicture result{.width = width, .height = height, .pixels = {}};

    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            result.pixels.push_back(static_cast<std::uint8_t>((x + y) % 3));
        }
    }

    return result;
}

bool bit(const CollisionMask& mask, std::int32_t x, std::int32_t y) {
    return ((mask.rows[(static_cast<std::size_t>(y) * mask.stride) + static_cast<std::size_t>(x / 8)] >> (x % 8)) &
            1U) != 0;
}

TargetSources sources() {
    TargetSources result;
    result.stop_sign = picture(5, 6);

    for (std::size_t angle = 0; angle < GIRDER_ANGLES; ++angle) {
        result.short_girders[angle] = picture(80 + static_cast<std::int32_t>(angle), 30);
        result.long_girders[angle] = picture(140, 40 + static_cast<std::int32_t>(angle));
    }

    return result;
}

}  // namespace

TEST_CASE("the target images keep where each picture is not 0, by handle", "[target images]") {
    const auto images = build_target_images(sources(), 43);
    REQUIRE(images[0].has_value());
    const CollisionMask& stop = images[0].value();
    CHECK(stop.width == 5);
    CHECK(stop.height == 6);
    CHECK(stop.stride == 4u);

    for (std::size_t angle = 0; angle < GIRDER_ANGLES; ++angle) {
        REQUIRE(images[1 + angle].has_value());
        REQUIRE(images[10 + angle].has_value());
        CHECK(images[1 + angle].value().width == 80 + static_cast<std::int32_t>(angle));
        CHECK(images[10 + angle].value().height == 40 + static_cast<std::int32_t>(angle));
    }

    CHECK_FALSE(bit(stop, 0, 0));
    CHECK(bit(stop, 1, 0));
    CHECK(bit(stop, 2, 0));
    CHECK_FALSE(bit(stop, 2, 1));
    CHECK(bit(stop, 4, 4));
}

TEST_CASE("from logic version 44 the level short girder is its top-left 70 x 20 pixels", "[target images]") {
    const auto cut = build_target_images(sources(), 44);
    REQUIRE(cut[5].has_value());
    const CollisionMask& level = cut[5].value();
    CHECK(level.width == 70);
    CHECK(level.height == 20);
    CHECK(level.stride == 12u);
    CHECK(bit(level, 69, 19) == ((69 + 19) % 3 != 0));
    REQUIRE(cut[4].has_value());
    CHECK(cut[4].value().width == 83);
}

TEST_CASE("the arrow images are the aim-arrow pictures whole", "[target images]") {
    std::array<ShapePicture, AIM_ARROW_COUNT> arrows;
    for (std::size_t arrow = 0; arrow < arrows.size(); ++arrow) {
        arrows[arrow] = picture(30 + static_cast<std::int32_t>(arrow), 20);
    }

    const auto images = build_arrow_images(arrows);
    REQUIRE(images.size() == ARROW_IMAGE_COUNT);
    REQUIRE(images[31].has_value());
    const CollisionMask& last = images[31].value();
    CHECK(last.width == 61);
    CHECK(last.height == 20);
    CHECK(last.stride == 8u);
    CHECK(bit(last, 60, 19) == ((60 + 19) % 3 != 0));
    CHECK_FALSE(bit(last, 0, 0));
}
