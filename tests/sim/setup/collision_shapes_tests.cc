// SPDX-License-Identifier: GPL-3.0-or-later
// The entity collision shapes (setup/collision_shapes.hh): the shapes
// cut from masks.img and the aim arrows. The installed game's
// pictures are compared with WA.exe's own shapes in tests/match-setup.
#include <wh/sim/setup/collision_shapes.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

// A picture whose pixel (x, y) is solid when (x + 2y) % 3 is 0.
ShapePicture pattern(std::int32_t width, std::int32_t height) {
    ShapePicture picture{.width = width, .height = height, .pixels = {}};

    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            picture.pixels.push_back((x + 2 * y) % 3 == 0 ? 7 : 0);
        }
    }

    return picture;
}

bool bit(const CollisionMask& mask, std::int32_t x, std::int32_t y) {
    const auto at = static_cast<std::size_t>(y) * mask.stride + static_cast<std::size_t>(x / 8);
    return ((mask.rows[at] >> (x % 8)) & 1) != 0;
}

// Every bit of `shape` is the picture's pixel at the rectangle's corner
// plus its position, and the padding is clear.
void check_cut(const CollisionShape& shape, const ShapePicture& picture, std::int32_t left, std::int32_t top) {
    const CollisionMask& mask = shape.mask;
    REQUIRE(mask.rows.size() == mask.stride * static_cast<std::size_t>(mask.height));

    for (std::int32_t y = 0; y < mask.height; ++y) {
        for (std::int32_t x = 0; x < static_cast<std::int32_t>(mask.stride) * 8; ++x) {
            CHECK(bit(mask, x, y) == (x < mask.width && picture.solid(left + x, top + y)));
        }
    }
}

}  // namespace

TEST_CASE("a picture is solid where its pixel is not 0, and nowhere outside it", "[setup][shapes]") {
    const ShapePicture picture = pattern(4, 3);
    CHECK(picture.solid(0, 0));
    CHECK_FALSE(picture.solid(1, 0));
    CHECK(picture.solid(1, 1));
    CHECK_FALSE(picture.solid(-1, 0));
    CHECK_FALSE(picture.solid(4, 0));
    CHECK_FALSE(picture.solid(0, -1));
    CHECK_FALSE(picture.solid(0, 3));
}

TEST_CASE("masks.img gives subtypes 2 to 9 their fixed rectangles", "[setup][shapes]") {
    ShapeSources sources;
    sources.masks = pattern(512, 64);
    const auto shapes = build_collision_shapes(sources);
    CHECK_FALSE(shapes[0].has_value());
    CHECK_FALSE(shapes[LANDSCAPE_SHAPE].has_value());

    struct Expected {
        std::size_t subtype;
        std::int32_t left, top, width, height, hot_x, hot_y;
        std::size_t stride;
    };

    const std::array<Expected, 8> expected{{
        {.subtype = 2, .left = 45, .top = 7, .width = 7, .height = 5, .hot_x = 3, .hot_y = 2, .stride = 4},
        {.subtype = 3, .left = 13, .top = 10, .width = 9, .height = 16, .hot_x = 4, .hot_y = 9, .stride = 4},
        {.subtype = 4, .left = 46, .top = 36, .width = 19, .height = 18, .hot_x = 9, .hot_y = 9, .stride = 4},
        {.subtype = 5, .left = 0, .top = 32, .width = 24, .height = 29, .hot_x = 12, .hot_y = 19, .stride = 4},
        {.subtype = 6, .left = 0, .top = 0, .width = 1, .height = 1, .hot_x = 0, .hot_y = 0, .stride = 4},
        {.subtype = 7, .left = 45, .top = 7, .width = 1, .height = 1, .hot_x = 0, .hot_y = 0, .stride = 4},
        {.subtype = 8, .left = 371, .top = 9, .width = 101, .height = 18, .hot_x = 47, .hot_y = -6, .stride = 16},
        {.subtype = 9, .left = 485, .top = 7, .width = 20, .height = 31, .hot_x = 10, .hot_y = 15, .stride = 4},
    }};

    for (const Expected& want : expected) {
        INFO("subtype " << want.subtype);
        REQUIRE(shapes[want.subtype].has_value());
        const CollisionShape& shape = shapes[want.subtype].value();
        CHECK_FALSE(shape.landscape);
        CHECK(shape.hot_x == want.hot_x);
        CHECK(shape.hot_y == want.hot_y);
        CHECK(shape.mask.width == want.width);
        CHECK(shape.mask.height == want.height);
        CHECK(shape.mask.stride == want.stride);
        check_cut(shape, sources.masks, want.left, want.top);
    }
}

TEST_CASE("each aim arrow gives a crop of at most 20 x 20 about its middle", "[setup][shapes]") {
    ShapeSources sources;
    sources.masks = pattern(512, 64);
    sources.aim_arrows[0] = pattern(60, 45);  // cropped: left 20, top 12
    sources.aim_arrows[1] = pattern(11, 7);   // smaller: the whole picture
    const auto shapes = build_collision_shapes(sources);

    const CollisionShape& big = shapes[FIRST_AIM_ARROW_SHAPE].value();
    CHECK(big.mask.width == 20);
    CHECK(big.mask.height == 21);
    CHECK(big.hot_x == 10);
    CHECK(big.hot_y == 10);
    check_cut(big, sources.aim_arrows[0], 20, 12);

    const CollisionShape& small = shapes[FIRST_AIM_ARROW_SHAPE + 1].value();
    CHECK(small.mask.width == 11);
    CHECK(small.mask.height == 7);
    CHECK(small.hot_x == 5);
    CHECK(small.hot_y == 3);
    check_cut(small, sources.aim_arrows[1], 0, 0);

    // An empty picture gives an empty shape at the last subtype.
    const CollisionShape& last = shapes[FIRST_AIM_ARROW_SHAPE + AIM_ARROW_COUNT - 1].value();
    CHECK(last.mask.width == 0);
    CHECK(last.mask.height == 0);
    CHECK(last.mask.rows.empty());
    CHECK(shapes.size() == FIRST_AIM_ARROW_SHAPE + AIM_ARROW_COUNT);
}

TEST_CASE("masks.img gives the landscape's fifteen cut shapes, each with a clear border of 5", "[setup][shapes]") {
    const ShapePicture picture = pattern(400, 70);
    const auto cuts = build_landscape_cuts(picture);
    CHECK_FALSE(cuts[0].has_value());

    struct Expected {
        std::size_t type;
        std::int32_t left, top, right, bottom, hot_x, hot_y;
    };

    for (const Expected& entry : {Expected{1, 46, 36, 65, 54, 55, 45}, Expected{2, 104, 8, 123, 34, 113, 19},
                                  Expected{3, 200, 3, 219, 26, 209, 19}, Expected{4, 136, 8, 155, 27, 145, 19},
                                  Expected{5, 165, 6, 188, 29, 176, 17}, Expected{6, 320, 0, 352, 32, 337, 19},
                                  Expected{7, 256, 0, 288, 32, 273, 19}, Expected{8, 288, 0, 320, 32, 305, 19},
                                  Expected{12, 224, 0, 230, 6, 227, 3}, Expected{13, 224, 8, 229, 13, 226, 10},
                                  Expected{14, 224, 16, 228, 20, 226, 18}, Expected{15, 224, 24, 227, 27, 225, 25}}) {
        CAPTURE(entry.type);
        REQUIRE(cuts[entry.type].has_value());
        const CollisionShape& shape = cuts[entry.type].value();
        CHECK(shape.hot_x == entry.hot_x - entry.left + 5);
        CHECK(shape.hot_y == entry.hot_y - entry.top + 5);
        CHECK(shape.mask.width == entry.right - entry.left + 10);
        CHECK(shape.mask.height == entry.bottom - entry.top + 10);

        for (std::int32_t y = 0; y < shape.mask.height; ++y) {
            for (std::int32_t x = 0; x < shape.mask.width; ++x) {
                const std::int32_t px = entry.left - 5 + x;
                const std::int32_t py = entry.top - 5 + y;
                const bool inside = px >= entry.left && px < entry.right && py >= entry.top && py < entry.bottom;
                CHECK(bit(shape.mask, x, y) == (inside && picture.solid(px, py)));
            }
        }
    }
}

TEST_CASE("the last three cut shapes come from the arrows mirrored below them", "[setup][shapes]") {
    const ShapePicture picture = pattern(400, 70);
    const auto cuts = build_landscape_cuts(picture);

    struct Expected {
        std::size_t type;
        std::int32_t left;
    };

    for (const Expected& entry : {Expected{9, 256}, Expected{10, 320}, Expected{11, 288}}) {
        CAPTURE(entry.type);
        REQUIRE(cuts[entry.type].has_value());
        const CollisionMask& mask = cuts[entry.type].value().mask;
        CHECK(cuts[entry.type].value().hot_y == 51 - 32 + 5);

        for (std::int32_t y = 0; y < 32; ++y) {
            for (std::int32_t x = 0; x < 32; ++x) {
                // Column c of the mirrored rows holds column 610 - c above.
                const std::int32_t column = entry.left + x;
                const bool mirrored = column >= 259 && column <= 354 && picture.solid(610 - column, y);
                CHECK(bit(mask, x + 5, y + 5) == (column >= 259 ? mirrored : picture.solid(column, y + 32)));
            }
        }
    }

    // A picture too small for the mirror keeps what it has.
    const auto narrow = build_landscape_cuts(pattern(300, 40));
    REQUIRE(narrow[9].has_value());
}
