// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::import_picture: the size question, the canvas a picture is
// centred or cropped on, the stretch, and black becoming entry 0.
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/colour_cut.hh>
#include <wh/assets/pictures/import_picture.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/pictures/rgb_picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

using wh::assets::import_picture;
using wh::assets::import_size;
using wh::assets::ImportFit;
using wh::assets::ImportSize;
using wh::assets::Rgb;
using wh::assets::RgbPicture;

namespace {

constexpr std::uint32_t WIDTH = wh::assets::CLASSIC_MAP_WIDTH;
constexpr std::uint32_t HEIGHT = wh::assets::CLASSIC_MAP_HEIGHT;
constexpr Rgb RED{.red = 200, .green = 0, .blue = 0};
constexpr Rgb BLUE{.red = 0, .green = 0, .blue = 200};
constexpr Rgb BLACK{};

RgbPicture filled(std::uint32_t width, std::uint32_t height, Rgb colour) {
    return RgbPicture{
        .width = width, .height = height, .pixels = std::vector<Rgb>(std::size_t{width} * height, colour)};
}

std::uint8_t pixel_at(const wh::assets::PalettedPicture& picture, std::size_t x, std::size_t y) {
    return picture.pixels.at((y * picture.width) + x);
}

}  // namespace

TEST_CASE("a picture's size decides the question: none, stretch or centre, shrink or crop", "[import_picture]") {
    CHECK(import_size(filled(WIDTH, HEIGHT, RED)) == ImportSize::EXACT);
    CHECK(import_size(filled(100, 50, RED)) == ImportSize::SMALLER);
    CHECK(import_size(filled(WIDTH, 10, RED)) == ImportSize::SMALLER);
    CHECK(import_size(filled(10, HEIGHT, RED)) == ImportSize::SMALLER);
    CHECK(import_size(filled(WIDTH + 1, 1, RED)) == ImportSize::LARGER);
    CHECK(import_size(filled(1, HEIGHT + 1, RED)) == ImportSize::LARGER);
}

TEST_CASE("a picture of the canvas's size keeps its pixels, its black at entry 0", "[import_picture]") {
    RgbPicture picture = filled(WIDTH, HEIGHT, RED);
    picture.pixels.at(5) = BLACK;
    for (const ImportFit fit : {ImportFit::STRETCH, ImportFit::PLACE}) {
        const auto imported = import_picture(picture, fit);
        CHECK(imported.width == WIDTH);
        CHECK(imported.height == HEIGHT);
        CHECK(imported.palette_count == 65);
        CHECK(imported.palette[1] == RED);
        CHECK(pixel_at(imported, 5, 0) == 0);
        CHECK(pixel_at(imported, 6, 0) == 1);
        CHECK(pixel_at(imported, WIDTH - 1, HEIGHT - 1) == 1);
    }
}

TEST_CASE("a smaller picture placed is centred on 0, the odd pixel to the right and bottom", "[import_picture]") {
    const auto imported = import_picture(filled(3, 3, RED), ImportFit::PLACE);
    // (1920 - 3) / 2 = 958 across, (696 - 3) / 2 = 346 down.
    CHECK(pixel_at(imported, 957, 346) == 0);
    CHECK(pixel_at(imported, 958, 345) == 0);
    CHECK(pixel_at(imported, 958, 346) == 1);
    CHECK(pixel_at(imported, 960, 348) == 1);
    CHECK(pixel_at(imported, 961, 348) == 0);
    CHECK(pixel_at(imported, 960, 349) == 0);
    std::size_t land = 0;
    for (const std::uint8_t pixel : imported.pixels) {
        land += pixel != 0 ? 1U : 0U;
    }
    CHECK(land == 9);
}

TEST_CASE("a larger picture placed keeps its middle, cutting the odd pixel from the right and bottom",
          "[import_picture]") {
    // Three columns more and one row more: one column cut on the left, two
    // on the right; no row cut at the top, one at the bottom.
    RgbPicture picture = filled(WIDTH + 3, HEIGHT + 1, RED);
    for (std::size_t y = 0; y < picture.height; ++y) {
        picture.pixels.at(y * picture.width) = BLUE;
    }
    for (std::size_t x = 0; x < picture.width; ++x) {
        picture.pixels.at((std::size_t{HEIGHT} * picture.width) + x) = BLUE;
    }
    picture.pixels.at((std::size_t{1} * picture.width) + 1) = BLUE;
    const auto imported = import_picture(picture, ImportFit::PLACE);
    REQUIRE(imported.palette_count == 65);
    // Blue sorts first: entry 1; red entry 2.
    CHECK(imported.palette[1] == BLUE);
    // The blue column at x = 0 and the blue row at the bottom are cut off.
    CHECK(pixel_at(imported, 0, 0) == 2);
    CHECK(pixel_at(imported, 0, 1) == 1);
    CHECK(pixel_at(imported, WIDTH - 1, HEIGHT - 1) == 2);
}

TEST_CASE("a picture stretched fills the canvas, blended between its pixels", "[import_picture]") {
    const RgbPicture two{.width = 2, .height = 1, .pixels = {RED, BLUE}};
    const auto imported = import_picture(two, ImportFit::STRETCH);
    CHECK(imported.palette_count == 65);
    const Rgb left = imported.palette.at(pixel_at(imported, 0, 0));
    const Rgb right = imported.palette.at(pixel_at(imported, WIDTH - 1, HEIGHT - 1));
    CHECK(left.red > left.blue);
    CHECK(right.blue > right.red);
    // Halfway across, red and blue are blended about evenly, not either one.
    const Rgb middle = imported.palette.at(pixel_at(imported, WIDTH / 2, HEIGHT / 2));
    CHECK(middle.red > 60);
    CHECK(middle.blue > 60);
    // Every row is the same.
    CHECK(pixel_at(imported, 700, 0) == pixel_at(imported, 700, HEIGHT - 1));
}

TEST_CASE("black stretched is still entry 0", "[import_picture]") {
    const RgbPicture half{.width = 2, .height = 1, .pixels = {BLACK, BLUE}};
    const auto black = import_picture(half, ImportFit::STRETCH);
    CHECK(pixel_at(black, 0, 0) == 0);
    CHECK(pixel_at(black, 400, 300) == 0);
    CHECK(pixel_at(black, WIDTH - 1, 0) != 0);
}

TEST_CASE("a larger picture stretched shrinks to the canvas", "[import_picture]") {
    const auto shrunk = import_picture(filled(WIDTH * 2, HEIGHT * 2, RED), ImportFit::STRETCH);
    CHECK(shrunk.palette[1] == RED);
    CHECK(pixel_at(shrunk, 0, 0) == 1);
    CHECK(pixel_at(shrunk, WIDTH - 1, HEIGHT - 1) == 1);
}

TEST_CASE("an empty picture, or one whose pixels don't fill it, gives an empty canvas", "[import_picture]") {
    for (const RgbPicture& picture : {RgbPicture{}, RgbPicture{.width = 3, .height = 0, .pixels = {}},
                                      RgbPicture{.width = 2, .height = 2, .pixels = {RED}}}) {
        const auto imported = import_picture(picture, ImportFit::STRETCH);
        CHECK(imported.width == WIDTH);
        CHECK(imported.palette_count == 65);
        CHECK(imported.pixels == std::vector<std::uint8_t>(std::size_t{WIDTH} * HEIGHT, 0));
    }
}

namespace {

// `width` x `height` of colours from a fixed sequence, each channel 1 to
// 255, with every third pixel pure black.
RgbPicture speckled(std::uint32_t width, std::uint32_t height) {
    std::uint32_t state = 1;
    const auto channel = [&state] {
        state = (state * 1664525U) + 1013904223U;
        return static_cast<std::uint8_t>(1U + ((state >> 24U) % 255U));
    };
    RgbPicture picture{.width = width, .height = height, .pixels = {}};
    for (std::size_t at = 0; at < std::size_t{width} * height; ++at) {
        picture.pixels.push_back(at % 3 == 2 ? BLACK : Rgb{.red = channel(), .green = channel(), .blue = channel()});
    }
    return picture;
}

}  // namespace

TEST_CASE("a picture of many colours keeps 64 and black, and every pure black pixel is 0", "[import_picture]") {
    constexpr std::uint32_t SPECKLED_WIDTH = 64;
    constexpr std::uint32_t SPECKLED_HEIGHT = 16;
    const RgbPicture picture = speckled(SPECKLED_WIDTH, SPECKLED_HEIGHT);
    // The cut alone carries a bright pixel's error onto some black pixel
    // after it, away from entry 0.
    const auto cut = wh::assets::cut_colours(picture, wh::assets::ColourCutOptions{.colours = 64, .dither = true});
    std::size_t moved = 0;
    for (std::size_t at = 0; at < picture.pixels.size(); ++at) {
        moved += picture.pixels[at] == BLACK && cut.pixels[at] != 0 ? 1U : 0U;
    }
    REQUIRE(moved > 0);

    const auto imported = import_picture(picture, ImportFit::PLACE);
    // Centred at (1920 - 64) / 2 = 928 across, (696 - 16) / 2 = 340 down.
    std::set<std::uint8_t> used;
    for (std::size_t y = 0; y < SPECKLED_HEIGHT; ++y) {
        for (std::size_t x = 0; x < SPECKLED_WIDTH; ++x) {
            const std::uint8_t pixel = pixel_at(imported, 928 + x, 340 + y);
            if (picture.pixels.at((y * SPECKLED_WIDTH) + x) == BLACK) {
                CHECK(pixel == 0);
            } else {
                used.insert(pixel);
            }
        }
    }
    used.erase(0);
    CHECK(used.size() == wh::assets::IMPORT_COLOURS);
}
