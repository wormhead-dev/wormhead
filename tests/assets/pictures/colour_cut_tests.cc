// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::cut_colours: black to entry 0, few colours kept as they are,
// the median cut's boxes and means, Floyd-Steinberg's error, and the limits.
#include <wh/assets/pictures/colour_cut.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/pictures/rgb_picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

using wh::assets::ColourCutOptions;
using wh::assets::cut_colours;
using wh::assets::Rgb;
using wh::assets::RgbPicture;

namespace {

RgbPicture picture_of(std::uint32_t width, std::uint32_t height, std::vector<Rgb> pixels) {
    return RgbPicture{.width = width, .height = height, .pixels = std::move(pixels)};
}

constexpr Rgb BLACK{};
constexpr Rgb RED{.red = 200, .green = 0, .blue = 0};
constexpr Rgb GREEN{.red = 0, .green = 200, .blue = 0};
constexpr Rgb BLUE{.red = 0, .green = 0, .blue = 200};

}  // namespace

TEST_CASE("black becomes entry 0 and a few colours keep an entry each", "[colour_cut]") {
    const auto cut = cut_colours(picture_of(2, 2, {BLACK, RED, GREEN, RED}));
    CHECK(cut.width == 2);
    CHECK(cut.height == 2);
    CHECK(cut.palette_count == 3);
    CHECK(cut.palette[0] == BLACK);
    // The shades sort by red, green, blue: green's first.
    CHECK(cut.palette[1] == GREEN);
    CHECK(cut.palette[2] == RED);
    CHECK(cut.pixels == std::vector<std::uint8_t>{0, 2, 1, 2});
}

TEST_CASE("a picture all black, empty, or short of pixels, has only entry 0", "[colour_cut]") {
    const auto black = cut_colours(picture_of(3, 1, {BLACK, BLACK, BLACK}));
    CHECK(black.palette_count == 1);
    CHECK(black.pixels == std::vector<std::uint8_t>{0, 0, 0});

    const auto empty = cut_colours(RgbPicture{});
    CHECK(empty.palette_count == 1);
    CHECK(empty.pixels.empty());

    const auto short_of_pixels = cut_colours(picture_of(2, 2, {RED}));
    CHECK(short_of_pixels.width == 2);
    CHECK(short_of_pixels.palette_count == 1);
    CHECK(short_of_pixels.pixels.empty());
}

TEST_CASE("the median cut splits the widest box where half its pixels lie", "[colour_cut]") {
    // Reds only, weighted 3, 1, 1 and 1: half the pixels are the first, so
    // the first box is that red alone, and the second the mean of the rest.
    const Rgb red10{.red = 10, .green = 0, .blue = 0};
    const Rgb red20{.red = 20, .green = 0, .blue = 0};
    const Rgb red200{.red = 200, .green = 0, .blue = 0};
    const Rgb red210{.red = 210, .green = 0, .blue = 0};
    const RgbPicture reds = picture_of(6, 1, {red10, red10, red10, red20, red200, red210});
    const auto two = cut_colours(reds, ColourCutOptions{.colours = 2, .dither = false});
    REQUIRE(two.palette_count == 3);
    CHECK(two.palette[1] == red10);
    // (20 + 200 + 210) / 3 = 143.3
    CHECK(two.palette[2] == Rgb{.red = 143, .green = 0, .blue = 0});
    CHECK(two.pixels == std::vector<std::uint8_t>{1, 1, 1, 1, 2, 2});

    // The second box spreads widest; half its three pixels lie up to 200.
    const auto three = cut_colours(reds, ColourCutOptions{.colours = 3, .dither = false});
    REQUIRE(three.palette_count == 4);
    CHECK(three.palette[1] == red10);
    CHECK(three.palette[2] == Rgb{.red = 110, .green = 0, .blue = 0});
    CHECK(three.palette[3] == red210);
    // Each pixel takes the nearest colour, whichever box it was in.
    CHECK(three.pixels == std::vector<std::uint8_t>{1, 1, 1, 1, 3, 3});

    SECTION("a box splits across its widest channel") {
        const auto across = cut_colours(picture_of(3, 1, {RED, GREEN, BLUE}), ColourCutOptions{.colours = 2});
        REQUIRE(across.palette_count == 3);
        // Sorted, the shades are blue, green, red; red spreads widest, so red
        // splits from the others, whose mean is (0, 100, 100).
        CHECK(across.palette[1] == Rgb{.red = 0, .green = 100, .blue = 100});
        CHECK(across.palette[2] == RED);
    }
}

TEST_CASE("Floyd-Steinberg passes each pixel's error right and down, and black stays entry 0", "[colour_cut]") {
    // 2 rows of grey 130 with one black pixel, 16 of grey 100, 16 of white.
    // Two colours: the greys' mean, 103, and white.
    constexpr std::uint32_t WIDTH = 64;
    const Rgb dark{.red = 100, .green = 100, .blue = 100};
    const Rgb middle{.red = 130, .green = 130, .blue = 130};
    const Rgb white{.red = 250, .green = 250, .blue = 250};
    std::vector<Rgb> pixels(std::size_t{WIDTH} * 2, middle);
    pixels.insert(pixels.end(), std::size_t{WIDTH} * 16, dark);
    pixels.insert(pixels.end(), std::size_t{WIDTH} * 16, white);
    const std::size_t black_at = 10;
    pixels.at(black_at) = BLACK;
    const RgbPicture picture = picture_of(WIDTH, 34, pixels);

    const auto plain = cut_colours(picture, ColourCutOptions{.colours = 2, .dither = false});
    REQUIRE(plain.palette_count == 3);
    CHECK(plain.palette[1] == Rgb{.red = 103, .green = 103, .blue = 103});
    CHECK(plain.palette[2] == white);
    const auto dithered = cut_colours(picture, ColourCutOptions{.colours = 2, .dither = true});
    CHECK(dithered.palette == plain.palette);

    const auto whites_in_middle = [](const std::vector<std::uint8_t>& cut) {
        std::size_t whites = 0;
        for (std::size_t at = 0; at < std::size_t{WIDTH} * 2; ++at) {
            whites += cut.at(at) == 2 ? 1U : 0U;
        }
        return whites;
    };
    // Undithered, 130 is always 103; dithered, its error makes some white.
    CHECK(whites_in_middle(plain.pixels) == 0);
    CHECK(whites_in_middle(dithered.pixels) > 0);
    CHECK(dithered.pixels.at(black_at) == 0);
    CHECK(plain.pixels.at(black_at) == 0);
}

TEST_CASE("a large picture's colours are counted across all its pixels", "[colour_cut]") {
    // 257 x 256 is more pixels than one slice of the count: blue and red come
    // first, green and more red only in the last row.
    constexpr std::uint32_t WIDTH = 257;
    constexpr std::uint32_t HEIGHT = 256;
    std::vector<Rgb> pixels(std::size_t{WIDTH} * HEIGHT, RED);
    pixels.front() = BLUE;
    const std::size_t last_row = std::size_t{WIDTH} * (HEIGHT - 1);
    for (std::size_t at = last_row; at < last_row + 99; ++at) {
        pixels.at(at) = GREEN;
    }
    const auto cut = cut_colours(picture_of(WIDTH, HEIGHT, pixels), ColourCutOptions{.colours = 2, .dither = false});
    REQUIRE(cut.palette_count == 3);
    // Red, with most pixels, keeps a box of its own; blue and green share
    // one, weighted 1 to 99.
    CHECK(cut.palette[1] == Rgb{.red = 0, .green = 198, .blue = 2});
    CHECK(cut.palette[2] == RED);
    CHECK(cut.pixels.at(last_row) == 1);
    CHECK(cut.pixels.back() == 2);
}

TEST_CASE("the colours asked for are kept between 1 and 255", "[colour_cut]") {
    std::vector<Rgb> ramp;
    for (std::uint32_t value = 1; value <= 300; ++value) {
        ramp.push_back(Rgb{
            .red = static_cast<std::uint8_t>(value % 256), .green = static_cast<std::uint8_t>(value / 256), .blue = 7});
    }
    const RgbPicture picture = picture_of(300, 1, ramp);
    CHECK(cut_colours(picture, ColourCutOptions{.colours = 0, .dither = false}).palette_count == 2);
    CHECK(cut_colours(picture, ColourCutOptions{.colours = 1000, .dither = false}).palette_count == 256);
    const auto sixty_four = cut_colours(picture);
    CHECK(sixty_four.palette_count == 65);
    for (const std::uint8_t pixel : sixty_four.pixels) {
        CHECK(pixel >= 1);
        CHECK(pixel <= 64);
    }
}

namespace {

// Three land pixels of near-black colours, then `bright` brighter colours
// of `weight` pixels each, then one transparent pixel.
wh::assets::PalettedPicture dark_and_bright(int bright, int weight) {
    wh::assets::PalettedPicture picture;
    picture.palette_count = static_cast<std::uint16_t>(bright + 4);
    picture.palette[1] = Rgb{.red = 1, .green = 0, .blue = 0};
    picture.palette[2] = Rgb{.red = 0, .green = 1, .blue = 0};
    picture.palette[3] = Rgb{.red = 0, .green = 0, .blue = 1};
    for (int index = 0; index < bright; ++index) {
        picture.palette.at(static_cast<std::size_t>(index) + 4) =
            Rgb{.red = static_cast<std::uint8_t>(index), .green = 200, .blue = static_cast<std::uint8_t>(255 - index)};
    }
    picture.pixels = {1, 2, 3};
    for (int index = 4; index < bright + 4; ++index) {
        picture.pixels.insert(picture.pixels.end(), static_cast<std::size_t>(weight), static_cast<std::uint8_t>(index));
    }
    picture.pixels.push_back(0);
    picture.width = static_cast<std::uint32_t>(picture.pixels.size());
    picture.height = 1;
    return picture;
}

}  // namespace

TEST_CASE("a colour map is cut to 112 colours and black, its transparent pixels kept", "[colour_cut]") {
    const auto picture = dark_and_bright(200, 1);
    const auto cut = wh::assets::cut_map_colours(picture);
    CHECK(cut.width == picture.width);
    CHECK(cut.palette_count == wh::assets::MOST_MAP_COLOURS);
    CHECK(cut.palette[0] == BLACK);
    CHECK(cut.palette[1] != BLACK);
    CHECK(cut.pixels.back() == 0);
    // As in WA.exe, land nearest to black may become 0 when no entry but 0
    // is black.
    CHECK(cut.pixels.front() == 0);
    for (std::size_t at = 3; at + 1 < cut.pixels.size(); ++at) {
        CHECK(cut.pixels[at] != 0);
    }
}

TEST_CASE("a map of many colours uses all 113 entries, and no pixel points past them", "[colour_cut]") {
    const auto cut = wh::assets::cut_map_colours(dark_and_bright(200, 3));
    REQUIRE(cut.palette_count == wh::assets::MOST_MAP_COLOURS);
    std::set<std::uint8_t> used;
    for (const std::uint8_t pixel : cut.pixels) {
        CHECK(pixel < cut.palette_count);
        used.insert(pixel);
    }
    CHECK(used.size() == wh::assets::MOST_MAP_COLOURS);
}

TEST_CASE("a map's palette entries no pixel uses, of black, or that repeat a colour, add no colour", "[colour_cut]") {
    const auto picture = dark_and_bright(200, 3);
    const auto cut = wh::assets::cut_map_colours(picture);

    auto unused = picture;
    for (std::size_t entry = 204; entry < 256; ++entry) {
        unused.palette.at(entry) = Rgb{.red = static_cast<std::uint8_t>(entry), .green = 9, .blue = 99};
    }
    CHECK(wh::assets::cut_map_colours(unused) == cut);

    // Land of an entry that is black counts as black: it adds no colour.
    auto black_land = picture;
    black_land.pixels.insert(black_land.pixels.begin(), std::uint8_t{204});
    ++black_land.width;
    CHECK(wh::assets::cut_map_colours(black_land).palette == cut.palette);

    // 113 colours, the middle bright one (entry 59) of 100 pixels, where the
    // cut's first split falls; then entry 114 repeats it for half of them.
    auto heavy = dark_and_bright(110, 1);
    const auto middle = heavy.pixels.begin() + 58;
    REQUIRE(*middle == 59);
    heavy.pixels.insert(middle, 99, std::uint8_t{59});
    heavy.width = static_cast<std::uint32_t>(heavy.pixels.size());
    auto repeated = heavy;
    repeated.palette.at(114) = repeated.palette.at(59);
    std::fill_n(repeated.pixels.begin() + 58, 50, std::uint8_t{114});
    CHECK(wh::assets::cut_map_colours(repeated) == wh::assets::cut_map_colours(heavy));
}

TEST_CASE("land of a black entry besides 0 adds no black entry, and ends at 0", "[colour_cut]") {
    // 203 colours, then three of the bright entries made black.
    auto picture = dark_and_bright(200, 1);
    const std::array<std::uint8_t, 3> blacks{50, 120, 190};
    for (const std::uint8_t entry : blacks) {
        picture.palette.at(entry) = BLACK;
    }
    const auto cut = wh::assets::cut_map_colours(picture);
    for (std::size_t entry = 1; entry < cut.palette_count; ++entry) {
        CHECK(cut.palette.at(entry) != BLACK);
    }
    for (std::size_t at = 0; at < picture.pixels.size(); ++at) {
        if (std::ranges::find(blacks, picture.pixels[at]) != blacks.end()) {
            CHECK(cut.pixels[at] == 0);
        }
    }
}

TEST_CASE("a split among shades equal in its channel keeps them in their colour order", "[colour_cut]") {
    // Green spreads widest. Sorted by green, the three of green 0 keep their
    // order as colours, red first: (1, 0, 5), (2, 0, 9), (3, 0, 1); then
    // (0, 200, 0). Half the pixels lie in the first two.
    const auto cut =
        cut_colours(picture_of(4, 1,
                               {Rgb{.red = 3, .green = 0, .blue = 1}, Rgb{.red = 0, .green = 200, .blue = 0},
                                Rgb{.red = 2, .green = 0, .blue = 9}, Rgb{.red = 1, .green = 0, .blue = 5}}),
                    ColourCutOptions{.colours = 2, .dither = false});
    REQUIRE(cut.palette_count == 3);
    CHECK(cut.palette[1] == Rgb{.red = 2, .green = 0, .blue = 7});
    CHECK(cut.palette[2] == Rgb{.red = 2, .green = 100, .blue = 1});
}

TEST_CASE("a colour map whose pixels don't fill it is cut to no pixels", "[colour_cut]") {
    wh::assets::PalettedPicture picture = dark_and_bright(200, 1);
    picture.height = 2;
    const auto cut = wh::assets::cut_map_colours(picture);
    CHECK(cut.width == picture.width);
    CHECK(cut.palette_count == wh::assets::MOST_MAP_COLOURS);
    CHECK(cut.pixels.empty());
}

TEST_CASE("when the cut's entry 1 comes out black, land the cut made 0 is 1", "[colour_cut]") {
    // The three near-blacks share entry 1, whose mean rounds to black.
    const auto cut = wh::assets::cut_map_colours(dark_and_bright(200, 5));
    REQUIRE(cut.palette[1] == BLACK);
    CHECK(cut.pixels.at(0) == 1);
    CHECK(cut.pixels.at(1) == 1);
    CHECK(cut.pixels.at(2) == 1);
    CHECK(cut.pixels.back() == 0);
}
