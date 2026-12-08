// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's sky gradient: the stops sampled from the key, the ramp, the
// Hilbert-curve dither, and block F's two paths.
#include <wh/renderer/art/sky_gradient.hh>

#include <support/image_record.hh>
#include <support/test_archive.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::renderer::Colour48;
using wh::renderer::SkyStops;
using wh::renderer::testing::image_record;
using wh::renderer::testing::test_archive;

namespace {

constexpr Rgb RED{200, 0, 0};
constexpr Rgb BLUE{0, 0, 200};
constexpr std::uint16_t FULL = 0xFF00;
constexpr std::uint16_t HALF = 0x8000;

wh::assets::Image picture(std::uint16_t width, std::uint16_t height, const std::vector<std::uint8_t>& pixels) {
    wh::assets::Image made;
    made.bits_per_pixel = 8;
    made.width = width;
    made.height = height;
    made.stride = width;
    // Sized once and then filled: GCC's array-bounds pass misreads a resize
    // after the copy.
    made.pixels = std::vector<std::uint8_t>(pixels.size() + wh::assets::IMAGE_SLACK, 0);
    std::ranges::copy(pixels, made.pixels.begin());
    return made;
}

Colour48 grey(std::uint16_t level) { return {.red = level, .green = level, .blue = level}; }

}  // namespace

TEST_CASE("the nearest colour weighs green most and skips index 0", "[sky-gradient]") {
    PaletteRegistry empty(1, 10);
    CHECK(wh::renderer::nearest_index(empty, grey(HALF)) == 0);
    PaletteRegistry bank(0, 10);
    static_cast<void>(bank.find_or_add(Rgb{0x80, 0x80, 0x80}));  // index 0, never chosen
    static_cast<void>(bank.find_or_add(Rgb{0x90, 0x80, 0x80}));  // 3 * 0x1000 away
    static_cast<void>(bank.find_or_add(Rgb{0x80, 0x90, 0x80}));  // 5 * 0x1000
    static_cast<void>(bank.find_or_add(Rgb{0x80, 0x80, 0x98}));  // 2 * 0x1800, a tie with the first
    CHECK(wh::renderer::nearest_index(bank, grey(HALF)) == 1);
    CHECK(wh::renderer::nearest_index(bank, {.red = HALF, .green = 0x9000, .blue = HALF}) == 2);
}

TEST_CASE("each stop is the mean of an 8 by 2 box, unheld indices keeping the colour before", "[sky-gradient]") {
    PaletteRegistry colours(1, 10);
    const std::uint8_t r = colours.find_or_add(RED).value();
    const std::uint8_t b = colours.find_or_add(BLUE).value();
    // 14 rows: the stops sample rows 0, 2, ..., 12 and the row under each.
    std::vector<std::uint8_t> pixels(std::size_t{8} * 14, b);
    std::fill_n(pixels.begin(), 16, r);
    // Row 2: below the range, past it, and an index not in use; red stays.
    std::fill_n(pixels.begin() + 16, 8, std::uint8_t{0});
    pixels.at(17) = 20;
    pixels.at(18) = 5;
    const SkyStops stops = wh::renderer::sample_sky_stops(picture(8, 14, pixels), colours);
    CHECK(stops.at(0) == Colour48{.red = 200 << 8, .green = 0, .blue = 0});
    CHECK(stops.at(1) == Colour48{.red = 100 << 8, .green = 0, .blue = 100 << 8});
    CHECK(stops.at(6) == Colour48{.red = 0, .green = 0, .blue = 200 << 8});
    // A one-row key wraps its row count: every stop past the first samples
    // outside it and keeps the last colour.
    const SkyStops one_row = wh::renderer::sample_sky_stops(picture(8, 1, std::vector<std::uint8_t>(8, r)), colours);
    CHECK(std::ranges::all_of(one_row, [](Colour48 stop) { return stop == Colour48{.red = 200 << 8}; }));
}

TEST_CASE("the ramp interpolates six segments, clamped where a segment runs long", "[sky-gradient]") {
    SkyStops stops{};
    stops.at(1) = grey(0x6000);
    CHECK(wh::renderer::sky_ramp(stops, 5).empty());
    const auto even = wh::renderer::sky_ramp(stops, 12);
    REQUIRE(even.size() == 12);
    CHECK(even.at(0) == grey(0));
    CHECK(even.at(1) == grey(0x3000));
    CHECK(even.at(2) == grey(0x6000));
    CHECK(even.at(3) == grey(0x3000));
    // 17 rows, segments of 2: row 16 is in the last segment, 6 rows into it.
    stops.at(5) = {.red = HALF, .green = HALF, .blue = 0};
    stops.at(6) = {.red = FULL, .green = 0, .blue = 0};
    const auto long_last = wh::renderer::sky_ramp(stops, 17);
    CHECK(long_last.at(16) == Colour48{.red = FULL, .green = 0, .blue = 0});
}

TEST_CASE("the dither writes every cell once with the bank's nearest colours", "[sky-gradient]") {
    PaletteRegistry bank(138, 249);
    const std::uint8_t black = bank.find_or_add(Rgb{0, 0, 0}).value();
    const std::uint8_t white = bank.find_or_add(Rgb{0xFF, 0xFF, 0xFF}).value();
    // A ramp of an exact colour: every cell of 64 by 100 (two tiles, the
    // second running past the bottom) is that colour.
    const std::vector<Colour48> exact(100, grey(FULL));
    const auto solid = wh::renderer::dither_sky(exact, bank);
    CHECK(solid.width == 64);
    CHECK(solid.height == 100);
    CHECK(std::all_of(solid.pixels.begin(), solid.pixels.begin() + (std::ptrdiff_t{64} * 100),
                      [&](std::uint8_t pixel) { return pixel == white; }));
    // Mid grey between black and white: the errors spread it to about half
    // of each.
    const std::vector<Colour48> mid(64, grey(HALF));
    const auto dithered = wh::renderer::dither_sky(mid, bank);
    const auto whites = std::count(dithered.pixels.begin(), dithered.pixels.begin() + (std::ptrdiff_t{64} * 64), white);
    const auto blacks = std::count(dithered.pixels.begin(), dithered.pixels.begin() + (std::ptrdiff_t{64} * 64), black);
    CHECK(whites + blacks == std::ptrdiff_t{64} * 64);
    CHECK(whites > 64 * 64 * 2 / 5);
    CHECK(blacks > 64 * 64 * 2 / 5);
    // One row is a tile of one cell; a bank with no colours leaves index 0.
    PaletteRegistry empty(138, 249);
    const auto single = wh::renderer::dither_sky(std::vector<Colour48>(1, grey(HALF)), empty);
    CHECK(single.height == 1);
    CHECK(single.pixel(0, 0) == 0);
}

TEST_CASE("block F loads gradient.img for the stock map and dithers a ramp otherwise", "[sky-gradient]") {
    // An 8 by 3 key of three colours.
    const auto key = image_record(8, 3, {RED, BLUE, Rgb{0, 200, 0}},
                                  {1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3});
    const auto level = test_archive({{.name = "gradient.img", .record = key}});
    const auto no_key = test_archive({{.name = "soil.img", .record = key}});

    PaletteRegistry bank(138, 249);
    CHECK_FALSE(wh::renderer::build_sky_gradient(nullptr, bank, 0, 696).picture.has_value());

    // The fast path: gradient.img itself, in the bank.
    const auto stock = wh::renderer::build_sky_gradient(&level, bank, 96, 696);
    REQUIRE(stock.picture.has_value());
    CHECK(stock.picture.value().width == 8);
    CHECK_FALSE(stock.source.has_value());
    CHECK(bank.added().size() == 3);
    CHECK_FALSE(wh::renderer::build_sky_gradient(&no_key, bank, 0, 696).picture.has_value());

    // Room for the whole key: its colours and the key again in the bank.
    PaletteRegistry roomy(138, 249);
    const auto tall = wh::renderer::build_sky_gradient(&level, roomy, 97, 696);
    REQUIRE(tall.picture.has_value());
    CHECK(tall.picture.value().width == 64);
    CHECK(tall.picture.value().height == 696 + 220);
    CHECK(tall.source.has_value());
    CHECK(roomy.added().size() == 3);

    // Room for one: the key's first colour, no source.
    PaletteRegistry tight(138, 249);
    const auto squeezed = wh::renderer::build_sky_gradient(&level, tight, 111, 500);
    CHECK(squeezed.picture.value().height == 500 + 220);
    CHECK_FALSE(squeezed.source.has_value());
    CHECK(tight.added().size() == 1);
    CHECK(tight.colour(tight.added().front()) == RED);

    CHECK_FALSE(wh::renderer::build_sky_gradient(&no_key, tight, 111, 500).picture.has_value());
}

TEST_CASE("block F's ramp starts from the bank's nearest colour to the key's top", "[sky-gradient]") {
    // White over black: the top stop is the grey between, which a bank of
    // black and white holds neither of. Taken as black, the nearer on the
    // tie, the ramp's top row is black throughout; grey there would dither
    // into both.
    constexpr Rgb BLACK{0, 0, 0};
    constexpr Rgb WHITE{0xFF, 0xFF, 0xFF};
    const auto key =
        image_record(8, 3, {WHITE, BLACK}, {1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2});
    const auto level = test_archive({{.name = "gradient.img", .record = key}});
    PaletteRegistry bank(138, 249);
    const std::uint8_t dark = bank.find_or_add(BLACK).value();
    static_cast<void>(bank.find_or_add(WHITE).value());
    // No room for the key's colours: the bank keeps its two. A tall map keeps
    // the ramp's first rows near black, so the errors stay small there.
    const auto sky = wh::renderer::build_sky_gradient(&level, bank, 112, 6000);
    REQUIRE(sky.picture.has_value());
    CHECK(bank.added().size() == 2);
    const wh::assets::Image& made = sky.picture.value();
    for (std::int32_t x = 0; x < made.width; ++x) {
        CHECK(made.pixel(x, 0) == dark);
    }

    // A bank holding no colour has none to give: the stop stays, and the
    // dither finds nothing either.
    PaletteRegistry empty(138, 249);
    const auto bare = wh::renderer::build_sky_gradient(&level, empty, 112, 500);
    REQUIRE(bare.picture.has_value());
    CHECK(empty.added().empty());
    CHECK(bare.picture.value().pixel(0, 0) == 0);
}
