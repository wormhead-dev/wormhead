// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::draw_wind_bar: the bar's picture redrawn for the
// wind, and the screen picture pushed for it.
#include <wh/renderer/match_view/world/wind_bar_draw.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::IndexedSurface;
using wh::renderer::Record;
using wh::renderer::match_view::WindBarScene;
namespace renderer = wh::renderer;

namespace {

constexpr std::int32_t BAR_WIDTH = 24;
constexpr std::int32_t BAR_HEIGHT = 18;
constexpr std::int32_t STRIP_WIDTH = 40;

// Arrow strips: the left one's column x holds 1 + x % 4, the right one's
// 5 + x % 4.
std::vector<std::uint8_t> strip(std::uint8_t first) {
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(STRIP_WIDTH) * 13);
    for (std::size_t index = 0; index < pixels.size(); ++index) {
        pixels[index] = static_cast<std::uint8_t>(first + (index % STRIP_WIDTH) % 4);
    }

    return pixels;
}

struct Fixture {
    std::vector<std::uint8_t> left = strip(1);
    std::vector<std::uint8_t> right = strip(5);
    IndexedSurface bar{BAR_WIDTH, BAR_HEIGHT};

    [[nodiscard]] WindBarScene scene(Fixed wind) const {
        return {.wind = wind,
                .arrow_phase = 0x30000,  // scrolled ((0x30000 * 8) >> 16) & 7 = 0
                .slide = Fixed::from_int(1),
                .view_width = 640,
                .view_height = 480,
                .background_colour = 9,
                .centre_colour = 8,
                .left_arrows = {.width = STRIP_WIDTH, .height = 13, .stride = STRIP_WIDTH, .pixels = left},
                .right_arrows = {.width = STRIP_WIDTH, .height = 13, .stride = STRIP_WIDTH, .pixels = right},
                .bar_image = ImageId{77}};
    }

    std::vector<Record> draw(const WindBarScene& scene) {
        renderer::DrawList list;
        REQUIRE(wh::renderer::match_view::draw_wind_bar(scene, bar, list).has_value());
        return {list.records().begin(), list.records().end()};
    }
};

}  // namespace

TEST_CASE("the wind bar is pushed at the bottom right of the view, slid down while it hides", "[wind-bar]") {
    Fixture fixture;
    // ((640 - 24 - 18) << 16) / 2 and ((480 - 18 - 6) << 16) / 2.
    CHECK(fixture.draw(fixture.scene(Fixed{})) ==
          std::vector<Record>{renderer::ScreenImage{.key = renderer::SortKey{0x10},
                                                    .x = Fixed::from_int(299),
                                                    .y = Fixed::from_int(228),
                                                    .image = ImageId{77},
                                                    .source_top = 0,
                                                    .source_right = BAR_WIDTH,
                                                    .source_bottom = BAR_HEIGHT,
                                                    .blit_flags = 0}});
    WindBarScene hiding = fixture.scene(Fixed{});
    hiding.slide = Fixed::from_raw(0x8000);
    // Half hidden: 16 pixels lower.
    CHECK(std::get<renderer::ScreenImage>(fixture.draw(hiding).front()).y == Fixed::from_int(244));
}

TEST_CASE("no wind clears the inside and draws the centre line only", "[wind-bar]") {
    Fixture fixture;
    (void)fixture.draw(fixture.scene(Fixed{}));
    CHECK(fixture.bar.at(2, 2) == 9);
    CHECK(fixture.bar.at(BAR_WIDTH - 3, BAR_HEIGHT - 3) == 9);
    CHECK(fixture.bar.at(1, 1) == 0);  // the frame is left alone
    CHECK(fixture.bar.at(BAR_WIDTH / 2, 0) == 8);
    CHECK(fixture.bar.at(BAR_WIDTH / 2, BAR_HEIGHT - 1) == 8);
}

TEST_CASE("the arrows run from the centre to the needle, scrolled by their phase", "[wind-bar]") {
    Fixture fixture;
    // Wind 1/6: three times it is just under 1/2, the needle ((20 * 32766) >>
    // 16) / 2 = 4 right of 12; the arrows from 14 up to it.
    (void)fixture.draw(fixture.scene(Fixed::from_raw(0x10000 / 6)));
    CHECK(fixture.bar.at(14, 3) == 8);  // the right strip from its column 0 ^ 7 = 7
    CHECK(fixture.bar.at(15, 3) == 5);
    CHECK(fixture.bar.at(16, 2) == 9);  // the needle's top
    CHECK(fixture.bar.at(16, 14) == 9); // and bottom
    CHECK(fixture.bar.at(16, 3) == 6);
    CHECK(fixture.bar.at(11, 3) == 9);       // nothing left of the centre

    // A strong wind the other way: the needle is kept to the inside, 10 left.
    Fixture left;
    WindBarScene westerly = left.scene(Fixed::from_int(-5));
    westerly.arrow_phase = 0x20000;  // scrolled 0
    (void)left.draw(westerly);
    CHECK(left.bar.at(2, 2) == 9);   // the needle's top
    CHECK(left.bar.at(2, 15) == 9);  // and bottom
    CHECK(left.bar.at(3, 3) == 2);   // the left strip from column 1
    CHECK(left.bar.at(10, 3) == 1);
}

TEST_CASE("the bar draws only inside its clip rectangle", "[wind-bar]") {
    Fixture fixture;
    fixture.bar.set_clip({.left = 0, .top = 0, .right = 10, .bottom = 10});
    (void)fixture.draw(fixture.scene(Fixed::from_int(-5)));
    CHECK(fixture.bar.at(9, 9) == 4);  // the left strip's column 7
    CHECK(fixture.bar.at(10, 3) == 0);
    CHECK(fixture.bar.at(BAR_WIDTH / 2, 0) == 0);
    // Clipped away entirely.
    Fixture away;
    away.bar.set_clip({.left = 20, .top = 0, .right = 20, .bottom = 0});
    (void)away.draw(away.scene(Fixed::from_int(5)));
    CHECK(away.bar.at(21, 3) == 0);
    Fixture below;
    below.bar.set_clip({.left = 0, .top = 17, .right = 24, .bottom = 18});
    (void)below.draw(below.scene(Fixed{}));
    CHECK(below.bar.at(12, 17) == 8);
    CHECK(below.bar.at(5, 17) == 0);
}

TEST_CASE("arrow strips too small to blit from are refused", "[wind-bar]") {
    Fixture fixture;
    WindBarScene scene = fixture.scene(Fixed::from_int(5));
    scene.right_arrows.height = 2;
    scene.right_arrows.pixels = scene.right_arrows.pixels.first(10);
    renderer::DrawList list;
    CHECK(wh::renderer::match_view::draw_wind_bar(scene, fixture.bar, list) ==
          std::unexpected(wh::renderer::match_view::WindBarDrawError::ARROWS_TOO_SMALL));
    scene = fixture.scene(Fixed::from_int(-5));
    scene.left_arrows.pixels = scene.left_arrows.pixels.first(10);
    CHECK(wh::renderer::match_view::draw_wind_bar(scene, fixture.bar, list) ==
          std::unexpected(wh::renderer::match_view::WindBarDrawError::ARROWS_TOO_SMALL));
}

TEST_CASE("bars too small for an inside, and clips that miss it, draw nothing there", "[wind-bar]") {
    const auto draw_on = [](IndexedSurface& bar, renderer::ClipRect clip) {
        const Fixture fixture;
        bar.set_clip(clip);
        renderer::DrawList list;
        REQUIRE(wh::renderer::match_view::draw_wind_bar(fixture.scene(Fixed{}), bar, list).has_value());
    };
    IndexedSurface narrow(4, 18);  // no inside: 2 >= 4 - 2
    draw_on(narrow, {0, 0, 4, 18});
    CHECK(narrow.at(2, 5) == 8);  // the centre line only
    CHECK(narrow.at(1, 5) == 0);
    IndexedSurface low(24, 4);
    draw_on(low, {0, 0, 24, 4});
    CHECK(low.at(5, 2) == 0);
    IndexedSurface empty(24, 0);
    draw_on(empty, {0, 0, 24, 0});

    // Clips left of the inside, above it, below it and right of the centre.
    for (const renderer::ClipRect clip :
         {renderer::ClipRect{0, 0, 2, 18}, renderer::ClipRect{0, 0, 24, 2}, renderer::ClipRect{0, 16, 24, 18},
          renderer::ClipRect{13, 0, 24, 18}, renderer::ClipRect{0, 0, 24, 0}, renderer::ClipRect{22, 0, 24, 18},
          renderer::ClipRect{0, 18, 24, 18}}) {
        IndexedSurface bar(24, 18);
        draw_on(bar, clip);
        CHECK(bar.at(5, 5) == 0);
    }
}

TEST_CASE("the bar's frame: a border and a centre line, the corners cut", "[wind-bar]") {
    constexpr std::int32_t BACKGROUND = 9;
    constexpr std::int32_t FRAME = 8;
    // 6 x 5: the border's rows and columns stop short of the corners, which
    // are colour 0; the inner corners and the centre column (x = 5 / 2) are
    // the frame's.
    const std::vector<std::uint8_t> drawn{
        0, 8, 8, 8, 8, 0,  //
        8, 8, 8, 9, 8, 8,  //
        8, 9, 8, 9, 9, 8,  //
        8, 8, 8, 9, 8, 8,  //
        0, 8, 8, 8, 8, 0,  //
    };
    constexpr std::int32_t WIDTH = 6;
    constexpr std::int32_t HEIGHT = 5;
    const std::vector<std::uint8_t> before(drawn.size(), 0x55);
    // Each clip leaves the picture as it was outside it; the clips reach the
    // rows' and columns' every refusal.
    const std::array clips{
        renderer::ClipRect{0, 0, WIDTH, HEIGHT}, renderer::ClipRect{0, 1, WIDTH, 4},
        renderer::ClipRect{0, 0, 1, HEIGHT},     renderer::ClipRect{5, 0, WIDTH, HEIGHT},
        renderer::ClipRect{2, 2, 3, 3},
    };

    for (const renderer::ClipRect& clip : clips) {
        CAPTURE(clip.left, clip.top, clip.right, clip.bottom);
        std::vector<std::uint8_t> pixels = before;
        IndexedSurface bar{WIDTH, HEIGHT, WIDTH, pixels};
        bar.set_clip(clip);
        wh::renderer::match_view::draw_wind_bar_frame(bar, BACKGROUND, FRAME);

        for (std::int32_t y = 0; y < HEIGHT; ++y) {
            for (std::int32_t x = 0; x < WIDTH; ++x) {
                const bool inside = x >= clip.left && x < clip.right && y >= clip.top && y < clip.bottom;
                const std::size_t at =
                    (static_cast<std::size_t>(y) * static_cast<std::size_t>(WIDTH)) + static_cast<std::size_t>(x);
                CHECK(pixels[at] == (inside ? drawn[at] : before[at]));
            }
        }
    }

    // A bar one pixel wide: its rows are empty.
    std::vector<std::uint8_t> narrow(3, 0x55);
    IndexedSurface thin{1, 3, 1, narrow};
    wh::renderer::match_view::draw_wind_bar_frame(thin, BACKGROUND, FRAME);
    CHECK(narrow == std::vector<std::uint8_t>{0, 8, 0});
}
