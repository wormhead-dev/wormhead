// SPDX-License-Identifier: GPL-3.0-or-later
// The land generator's drawing: the game's picture geometry, the clipped
// pixel store, the colour-keyed blit and the filled circle.
#include <landgen/picture_ops.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

using wh::assets::Image;
using wh::assets::landgen::blank_picture;
using wh::assets::landgen::blit_keyed;
using wh::assets::landgen::fill_disc;
using wh::assets::landgen::set_pixel;

namespace {

// The picture as rows of '#' (set) and '.' (0).
std::string drawn(const Image& picture) {
    std::string out;

    for (std::int32_t y = 0; y < picture.height; ++y) {
        for (std::int32_t x = 0; x < picture.width; ++x) {
            out += picture.pixel(x, y) != 0 ? '#' : '.';
        }

        out += '\n';
    }

    return out;
}

}  // namespace

TEST_CASE("a blank picture has the game's stride and zeroed rows and slack", "[landgen]") {
    const Image one_bit = blank_picture(1, 33, 3);
    CHECK(one_bit.bits_per_pixel == 1);
    CHECK(one_bit.flags == 1);
    CHECK(one_bit.stride == 8);
    CHECK(one_bit.pixels.size() == std::size_t{8} * 3 + wh::assets::IMAGE_SLACK);
    const Image eight_bit = blank_picture(8, 5, 2);
    CHECK(eight_bit.stride == 8);
    CHECK(eight_bit.pixels == std::vector<std::uint8_t>(16 + wh::assets::IMAGE_SLACK, 0));
}

TEST_CASE("set_pixel stores inside the picture only, a 1-bit pixel set for any value but 0", "[landgen]") {
    Image picture = blank_picture(8, 3, 2);

    for (const auto& [x, y] : {std::pair{-1, 0}, std::pair{0, -1}, std::pair{3, 0}, std::pair{0, 2}}) {
        set_pixel(picture, x, y, 9);
    }

    CHECK(picture.pixels == std::vector<std::uint8_t>(8 + wh::assets::IMAGE_SLACK, 0));
    set_pixel(picture, 2, 1, 9);
    CHECK(picture.pixel(2, 1) == 9);

    Image mask = blank_picture(1, 10, 1);
    set_pixel(mask, 9, 0, 200);
    set_pixel(mask, 3, 0, 1);
    CHECK(mask.pixels[1] == 0b10);
    CHECK(mask.pixels[0] == 0b1000);
    set_pixel(mask, 3, 0, 0);
    CHECK(mask.pixels[0] == 0);
}

TEST_CASE("blit_keyed copies the source's non-0 pixels, clipped on every side", "[landgen]") {
    Image source = blank_picture(8, 3, 3);

    for (std::int32_t y = 0; y < 3; ++y) {
        for (std::int32_t x = 0; x < 3; ++x) {
            set_pixel(source, x, y, x == 1 && y == 1 ? 0 : 5);
        }
    }

    Image art = blank_picture(8, 4, 4);
    set_pixel(art, 2, 2, 7);
    blit_keyed(art, 1, 1, source);
    CHECK(drawn(art) == "....\n.###\n.###\n.###\n");
    CHECK(art.pixel(2, 2) == 7);  // under the source's transparent pixel
    CHECK(art.pixel(1, 1) == 5);

    Image corner = blank_picture(8, 4, 4);
    blit_keyed(corner, -2, -2, source);
    CHECK(drawn(corner) == "#...\n....\n....\n....\n");
    Image far = blank_picture(8, 4, 4);
    blit_keyed(far, 3, 3, source);
    CHECK(drawn(far) == "....\n....\n....\n...#\n");

    Image mask = blank_picture(1, 4, 4);
    blit_keyed(mask, 0, 0, source);
    CHECK(drawn(mask) == "###.\n#.#.\n###.\n....\n");
}

TEST_CASE("fill_disc draws the game's filled circle row by row", "[landgen]") {
    Image picture = blank_picture(1, 7, 7);
    fill_disc(picture, 1, 3, 3, 0);
    CHECK(drawn(picture) == ".......\n.......\n.......\n.......\n.......\n.......\n.......\n");
    fill_disc(picture, 1, 3, 3, 1);
    CHECK(drawn(picture) == ".......\n.......\n.......\n...#...\n.......\n.......\n.......\n");
    fill_disc(picture, 1, 3, 3, 3);
    // r = 3: rows k = 0, 1, 2 reach floor(sqrt(12 - k (k + 1))) = 3, 3, 2.
    CHECK(drawn(picture) == ".......\n..###..\n.#####.\n.#####.\n.#####.\n..###..\n.......\n");
    fill_disc(picture, 0, 3, 3, 1);
    CHECK(drawn(picture) == ".......\n..###..\n.#####.\n.##.##.\n.#####.\n..###..\n.......\n");
}
