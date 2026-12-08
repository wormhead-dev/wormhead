// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::cpu::SurfaceRaster: the driver's pixel writes made at once
// on an 8-bit surface: its size and clip, fills, blits, the dithered
// checkerboard and the device surface draws, each clipped.
#include <wh/renderer/cpu/surface_raster.hh>

#include <support/picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <vector>

using wh::renderer::ClipRect;
using wh::renderer::ImageView;
using wh::renderer::IndexedSurface;
using wh::renderer::cpu::SurfaceRaster;
using wh::renderer::testing::picture;

TEST_CASE("a surface raster answers with its surface's size and clip", "[surface-raster]") {
    IndexedSurface surface(5, 3);
    SurfaceRaster raster(surface);
    CHECK(raster.width() == 5);
    CHECK(raster.height() == 3);
    raster.set_clip({.left = 1, .top = 0, .right = 4, .bottom = 2});
    CHECK(raster.clip() == ClipRect{.left = 1, .top = 0, .right = 4, .bottom = 2});
    CHECK(surface.clip() == raster.clip());
}

TEST_CASE("a surface raster puts pixels and fills rows on its surface", "[surface-raster]") {
    IndexedSurface surface(4, 3);
    SurfaceRaster raster(surface);
    raster.put_pixel(0, 0, 7);
    raster.fill({.left = 1, .top = 1, .right = 3, .bottom = 3}, 0x105);
    CHECK(picture(surface) == std::vector<std::string>{"7...", ".55.", ".55."});
}

TEST_CASE("a surface raster blits by WA.exe's blit rules", "[surface-raster]") {
    IndexedSurface surface(3, 2);
    SurfaceRaster raster(surface);
    const std::array<std::uint8_t, 2> bytes{1, 2};
    const ImageView view{.width = 2, .height = 1, .stride = 2, .pixels = bytes};
    CHECK(raster.blit({.x = 1, .y = 1, .width = 2, .height = 1, .source = view}).has_value());
    CHECK(picture(surface) == std::vector<std::string>{"...", ".12"});
}

TEST_CASE("a dither draws the picture's non-zero pixels on one colour of the checkerboard", "[surface-raster]") {
    IndexedSurface surface(4, 4);
    SurfaceRaster raster(surface);
    const std::array<std::uint8_t, 4> bytes{1, 0, 3, 4};
    const ImageView view{.width = 2, .height = 2, .stride = 2, .pixels = bytes};

    SECTION("pixels past the picture's right and bottom edges are skipped") {
        raster.dither({.x = 1, .y = 1, .width = 3, .height = 3, .source = view}, 0);
        CHECK(picture(surface) == std::vector<std::string>{"....", "....", ".3..", "...."});
    }

    SECTION("the parity moves the checkerboard by one") {
        raster.dither({.x = 0, .y = 0, .width = 2, .height = 2, .source = view}, 1);
        CHECK(picture(surface) == std::vector<std::string>{"1...", ".4..", "....", "...."});
    }

    SECTION("pixels before the picture's left and top edges are skipped") {
        raster.dither({.x = 0, .y = 0, .width = 2, .height = 2, .source = view, .source_x = -1, .source_y = -1}, 0);
        CHECK(picture(surface) == std::vector<std::string>{"....", "....", "....", "...."});
    }

    SECTION("only pixels inside the clip rectangle are visited") {
        raster.set_clip({.left = 1, .top = 1, .right = 2, .bottom = 2});
        raster.dither({.x = 0, .y = 0, .width = 2, .height = 2, .source = view}, 1);
        CHECK(picture(surface) == std::vector<std::string>{"....", ".4..", "....", "...."});
    }

    SECTION("an empty rectangle draws nothing") {
        raster.dither({.x = 0, .y = 0, .width = 0, .height = 2, .source = view}, 1);
        raster.dither({.x = 0, .y = 0, .width = 2, .height = 0, .source = view}, 1);
        CHECK(picture(surface) == std::vector<std::string>{"....", "....", "....", "...."});
    }

    SECTION("a rectangle ending left of or above the clip at the 32-bit limits draws nothing") {
        constexpr std::int32_t LOWEST = std::numeric_limits<std::int32_t>::min();
        constexpr std::int32_t WIDEST = std::numeric_limits<std::int32_t>::max();
        raster.set_clip({.left = 1, .top = 1, .right = 4, .bottom = 4});
        raster.dither({.x = LOWEST, .y = 0, .width = WIDEST, .height = 4, .source = view, .source_x = LOWEST}, 0);
        raster.dither({.x = 0, .y = LOWEST, .width = 4, .height = WIDEST, .source = view, .source_y = LOWEST}, 0);
        CHECK(picture(surface) == std::vector<std::string>{"....", "....", "....", "...."});
    }

    SECTION("a rectangle starting near the lower 32-bit limit draws its columns and rows inside the clip") {
        constexpr std::int32_t START = std::numeric_limits<std::int32_t>::min() + 3;
        constexpr std::int32_t WIDEST = std::numeric_limits<std::int32_t>::max();
        // Its last two columns, and its last two rows, are 0 and 1, which read
        // the picture's columns and rows 0 and 1.
        raster.dither({.x = START, .y = 0, .width = WIDEST, .height = 2, .source = view, .source_x = START}, 1);
        CHECK(picture(surface) == std::vector<std::string>{"1...", ".4..", "....", "...."});
        raster.fill({.left = 0, .top = 0, .right = 4, .bottom = 4}, 0);
        raster.dither({.x = 0, .y = START, .width = 2, .height = WIDEST, .source = view, .source_y = START}, 1);
        CHECK(picture(surface) == std::vector<std::string>{"1...", ".4..", "....", "...."});
    }
}

TEST_CASE("a surface blit is keyed on index 0 or copied, inside the clip rectangle", "[surface-raster]") {
    IndexedSurface surface(4, 3);
    SurfaceRaster raster(surface);
    raster.fill({.left = 0, .top = 0, .right = 4, .bottom = 3}, 9);
    const std::array<std::uint8_t, 4> bytes{1, 0, 0, 2};
    const ImageView view{.width = 2, .height = 2, .stride = 2, .pixels = bytes};

    SECTION("keyed, index 0 leaves the surface's pixel") {
        CHECK(raster.blit_surface({.source = view, .x = 1, .y = 0, .width = 2, .height = 2}));
        CHECK(picture(surface) == std::vector<std::string>{"9199", "9929", "9999"});
    }

    SECTION("copied, index 0 is drawn too") {
        CHECK(raster.blit_surface({.source = view, .x = 1, .y = 0, .width = 2, .height = 2, .keyed = false}));
        CHECK(picture(surface) == std::vector<std::string>{"91.9", "9.29", "9999"});
    }

    SECTION("clipped to the clip rectangle") {
        raster.set_clip({.left = 2, .top = 1, .right = 4, .bottom = 3});
        CHECK(raster.blit_surface({.source = view, .x = 1, .y = 0, .width = 2, .height = 2, .keyed = false}));
        CHECK(picture(surface) == std::vector<std::string>{"9999", "9929", "9999"});
    }

    SECTION("a rectangle wholly outside the clip rectangle, or turned inside out, draws nothing") {
        CHECK(raster.blit_surface({.source = view, .x = 4, .y = 0, .width = 2, .height = 2}));
        CHECK(raster.blit_surface({.source = view, .x = -2, .y = 0, .width = 2, .height = 2}));
        CHECK(raster.blit_surface({.source = view, .x = 0, .y = 3, .width = 2, .height = 2}));
        CHECK(raster.blit_surface({.source = view, .x = 0, .y = -2, .width = 2, .height = 2}));
        CHECK(raster.blit_surface({.source = view, .x = 2, .y = 0, .width = -1, .height = 2}));
        CHECK(picture(surface) == std::vector<std::string>{"9999", "9999", "9999"});
    }

    SECTION("a row past the source's bytes is the fault") {
        const ImageView short_view{.width = 2, .height = 1, .stride = 2, .pixels = std::span(bytes).first(2)};
        CHECK_FALSE(raster.blit_surface({.source = short_view, .x = 0, .y = 0, .width = 2, .height = 2}));
    }
}
