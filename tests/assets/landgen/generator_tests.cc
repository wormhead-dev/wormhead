// SPDX-License-Identifier: GPL-3.0-or-later
// The generator's LCG, the cell grid and the masks from the art.
#include <landgen/generator.hh>
#include <landgen/picture_ops.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>

using wh::assets::landgen::advance_random;
using wh::assets::landgen::blank_picture;
using wh::assets::landgen::build_mask_from_art;
using wh::assets::landgen::Cell;
using wh::assets::landgen::classify_cells;
using wh::assets::landgen::Generator;
using wh::assets::landgen::set_pixel;

TEST_CASE("the generator's LCG multiplies by 1664525 and adds 1013904223", "[landgen]") {
    Generator generator;
    CHECK(advance_random(generator) == 0x3C6EF35Fu);
    CHECK(generator.random == 0x3C6EF35Fu);
    CHECK(advance_random(generator) == 0x3C6EF35Fu * 1664525u + 1013904223u);
    generator.random = 0xFFFFFFFFu;
    CHECK(advance_random(generator) == 0xFFFFFFFFu * 1664525u + 1013904223u);
}

TEST_CASE("cells are empty, partial or solid by the art's 8 x 8 pixels", "[landgen]") {
    Generator generator;
    generator.art = blank_picture(8, 24, 8);

    for (std::int32_t y = 0; y < 8; ++y) {
        for (std::int32_t x = 8; x < 24; ++x) {
            set_pixel(generator.art, x, y, 4);
        }
    }

    set_pixel(generator.art, 9, 7, 0);
    generator.cells = blank_picture(8, 3, 1);
    set_pixel(generator.cells, 0, 0, std::to_underlying(Cell::RESERVED));
    classify_cells(generator, 0, 1, 3, 1);
    CHECK(generator.cells.pixel(0, 0) == std::to_underlying(Cell::RESERVED));  // outside the columns asked
    CHECK(generator.cells.pixel(1, 0) == std::to_underlying(Cell::PARTIAL));
    CHECK(generator.cells.pixel(2, 0) == std::to_underlying(Cell::SOLID));
    classify_cells(generator, 0, 0, 1, 1);
    CHECK(generator.cells.pixel(0, 0) == std::to_underlying(Cell::EMPTY));
}

TEST_CASE("a mask from the art sets the non-0 pixels of the first width / 8 * 8 columns", "[landgen]") {
    Generator generator;
    generator.width = 12;
    generator.height = 2;
    generator.art = blank_picture(8, 12, 2);

    for (const auto& [x, y] : {std::pair{0, 0}, std::pair{7, 1}, std::pair{8, 0}, std::pair{11, 1}}) {
        set_pixel(generator.art, x, y, 3);
    }

    auto mask = blank_picture(1, 12, 2);
    set_pixel(mask, 1, 0, 1);  // cleared again: the packer rewrites whole bytes
    build_mask_from_art(generator, mask);
    CHECK(mask.pixel(0, 0) == 1);
    CHECK(mask.pixel(1, 0) == 0);
    CHECK(mask.pixel(7, 1) == 1);
    CHECK(mask.pixel(8, 0) == 0);
    CHECK(mask.pixel(11, 1) == 0);
}
