// SPDX-License-Identifier: GPL-3.0-or-later
// The random terrain's surface (landgen/surface.hh): the texture and the
// grass along tops and undersides.
#include <landgen/generator.hh>
#include <landgen/picture_ops.hh>
#include <landgen/surface.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using namespace wh::assets::landgen;
using wh::assets::Image;

namespace {

Generator generator(std::int32_t width, std::int32_t height) {
    Generator made;
    made.width = width;
    made.height = height;
    made.art = blank_picture(8, static_cast<std::uint16_t>(width), static_cast<std::uint16_t>(height));
    return made;
}

void fill(Image& picture, std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom,
          std::uint8_t value) {
    for (std::int32_t y = top; y < bottom; ++y) {
        for (std::int32_t x = left; x < right; ++x) {
            set_pixel(picture, x, y, value);
        }
    }
}

}  // namespace

TEST_CASE("the texture repeats every 256 pixels over the land, whole groups of 8 columns only", "[landgen]") {
    Image texture = blank_picture(8, 256, 256);

    for (std::int32_t y = 0; y < 256; ++y) {
        for (std::int32_t x = 0; x < 256; ++x) {
            set_pixel(texture, x, y, static_cast<std::uint8_t>(10 + (x + y) % 7));
        }
    }

    CHECK(texture_readable(texture));
    CHECK_FALSE(texture_readable(blank_picture(8, 16, 16)));

    Generator made = generator(300, 260);
    fill(made.art, 0, 0, 300, 260, 1);
    set_pixel(made.art, 3, 3, 0);
    made.texture = &texture;
    apply_texture(made);
    CHECK(made.art.pixel(0, 0) == 10);
    CHECK(made.art.pixel(3, 3) == 0);
    CHECK(made.art.pixel(256, 0) == 10);  // the next run starts at the texture's column 0
    CHECK(made.art.pixel(259, 258) == texture.pixel(3, 2));
    CHECK(made.art.pixel(299, 0) == 1);  // 44 columns past 256: 40 copied, 4 left
    CHECK(made.art.pixel(295, 0) == texture.pixel(39, 0));
}

TEST_CASE("the grass edges the tops and undersides of each run of land", "[landgen]") {
    // grass.img: 128 columns, 8 rows. The top edge (columns 0..63) has rows
    // 2..4, the underside's (64..127) rows 1..5, column 70 empty.
    Image grass = blank_picture(8, 128, 8);
    fill(grass, 0, 2, 64, 5, 7);
    fill(grass, 64, 1, 128, 6, 8);
    fill(grass, 70, 0, 71, 8, 0);

    // One column of land from row 10 to row 30, another reaching row 0, a
    // floating run in column 70.
    Generator made = generator(80, 40);
    fill(made.art, 5, 10, 6, 31, 1);
    fill(made.art, 6, 0, 7, 40, 1);
    fill(made.art, 70, 10, 71, 20, 1);
    fill(made.art, 7, 1, 8, 20, 1);  // row 0 above it empty
    made.grass = &grass;
    apply_grass(made, -1);
    // The top: moved to row 0 of the edge, so rows 10..12 take grass rows 2..3
    // (the bottom row excluded), the rest of the upper half kept.
    CHECK(made.art.pixel(5, 10) == 7);
    CHECK(made.art.pixel(5, 11) == 7);
    CHECK(made.art.pixel(5, 12) == 1);
    // The underside: moved to the bottom, so the run's last rows take it.
    CHECK(made.art.pixel(5, 30) == 8);
    CHECK(made.art.pixel(5, 29) == 8);
    CHECK(made.art.pixel(5, 26) == 1);
    // Land up to row 0 has no top edge.
    CHECK(made.art.pixel(6, 0) == 1);
    CHECK(made.art.pixel(7, 1) == 1);
    // Column 70's underside edge is empty: transparent.
    CHECK(made.art.pixel(70, 19) == 0);

    // Terrain versions -1 and -2 keep grass.img's rows.
    Generator old = generator(80, 40);
    fill(old.art, 5, 10, 6, 31, 1);
    old.grass = &grass;
    apply_grass(old, -2);
    CHECK(old.art.pixel(5, 10) == 0);
    CHECK(old.art.pixel(5, 11) == 0);
    CHECK(old.art.pixel(5, 12) == 7);
}
