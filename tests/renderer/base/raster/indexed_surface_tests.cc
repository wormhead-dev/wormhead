// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::IndexedSurface: a cleared surface clipped to itself, pixels
// dropped outside the clip rectangle, runs of a colour's low byte, and a
// surface on pixels the caller owns.
#include <wh/renderer/raster/indexed_surface.hh>

#include <support/picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

using wh::renderer::ClipRect;
using wh::renderer::IndexedSurface;
using wh::renderer::testing::picture;

TEST_CASE("a new surface is index 0 and clipped to itself", "[surface]") {
    const IndexedSurface surface(3, 2);
    CHECK(surface.width() == 3);
    CHECK(surface.height() == 2);
    CHECK(surface.pixels().size() == 6);
    CHECK(surface.clip() == ClipRect{0, 0, 3, 2});
    CHECK(picture(surface) == std::vector<std::string>{"...", "..."});
}

TEST_CASE("a pixel outside the clip rectangle is dropped", "[surface]") {
    IndexedSurface surface(4, 3);
    surface.set_clip({1, 1, 3, 2});
    surface.put_pixel(0, 1, 1);
    surface.put_pixel(3, 1, 1);
    surface.put_pixel(1, 0, 1);
    surface.put_pixel(1, 2, 1);
    surface.put_pixel(1, 1, 2);
    surface.put_pixel(2, 1, 0x103);  // the low byte
    CHECK(picture(surface) == std::vector<std::string>{"....", ".23.", "...."});
}

TEST_CASE("an unclipped writer writes the bytes themselves", "[surface]") {
    IndexedSurface surface(3, 2);
    surface.set_clip({0, 0, 1, 1});
    surface.bytes()[4] = 5;  // outside the clip
    CHECK(picture(surface) == std::vector<std::string>{"...", ".5."});
}

TEST_CASE("a run fills from its start, and an empty one fills nothing", "[surface]") {
    IndexedSurface surface(4, 2);
    surface.fill_run(1, 1, 3, 7);
    surface.fill_run(0, 0, 0, 7);
    CHECK(picture(surface) == std::vector<std::string>{"....", ".777"});
    CHECK(surface.at(3, 1) == 7);
}

TEST_CASE("a surface on the caller's pixels writes them, rows a stride apart", "[surface]") {
    std::vector<std::uint8_t> pixels(std::size_t{4} * 2, 9);
    IndexedSurface surface(3, 2, 4, pixels);
    CHECK(surface.stride() == 4);
    CHECK(surface.clip() == ClipRect{0, 0, 3, 2});
    surface.fill_run(0, 1, 3, 5);
    // The fourth byte of each row lies outside the surface and stays.
    CHECK(pixels == std::vector<std::uint8_t>{9, 9, 9, 9, 5, 5, 5, 9});
}
