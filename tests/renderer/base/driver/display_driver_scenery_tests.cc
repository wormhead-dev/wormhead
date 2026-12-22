// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::DisplayDriver's scenery: the sky strips the driver makes, keeps
// and draws, and the landscape's cells it saves, restores and draws.
#include <wh/renderer/cpu/backend.hh>
#include <wh/renderer/driver/sprite_set.hh>

#include <support/picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::ImageSet;
using wh::renderer::IndexedImage;
using wh::renderer::RasterError;
using wh::renderer::cpu::Backend;
using wh::renderer::testing::picture;
namespace driver = wh::renderer::driver;

namespace {

constexpr Fixed pixels(std::int32_t value) { return Fixed::from_int(value); }

const wh::renderer::SpriteSet& no_sprites() {
    static const wh::renderer::SpriteSet SPRITES;
    return SPRITES;
}

void draw(Backend& backend, const driver::Call& call) { REQUIRE(backend.draw(call).has_value()); }

constexpr std::uint8_t BACKGROUND = 7;

// A backend whose buffer is all `background`.
std::unique_ptr<Backend> backend(std::int32_t width, std::int32_t height, const ImageSet& images) {
    auto made = std::make_unique<Backend>(width, height, no_sprites(), images);
    draw(*made, driver::FillRect{0, 0, width, height, BACKGROUND});
    return made;
}

// A picture whose pixel at (x, y) is `pixel(x, y)`, rows `stride` apart.
template <typename Pixel>
IndexedImage make_picture(std::int32_t width, std::int32_t height, std::int32_t stride, Pixel pixel) {
    IndexedImage made{
        .width = width,
        .height = height,
        .stride = stride,
        .pixels = std::vector<std::uint8_t>(static_cast<std::size_t>(stride) * static_cast<std::size_t>(height))};

    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < stride; ++x) {
            made.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(stride)) +
                        static_cast<std::size_t>(x)] = pixel(x, y);
        }
    }

    return made;
}

// The buffer as rows of characters, made by `pixel(x, y)` returning the
// index or the background where nothing is drawn.
template <typename Pixel>
std::vector<std::string> expected(std::int32_t width, std::int32_t height, Pixel pixel) {
    wh::renderer::IndexedSurface surface(width, height);

    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            surface.put_pixel(x, y, pixel(x, y));
        }
    }

    return picture(surface);
}

// A 64-wide sky whose pixel is 1 + (x + 3y) % 9, with one 0 at (12, 1).
std::uint8_t sky_pixel(std::int32_t x, std::int32_t y) {
    return x == 12 && y == 1 ? std::uint8_t{0} : static_cast<std::uint8_t>(1 + ((x + (3 * y)) % 9));
}

constexpr ImageId SKY_A{1};
constexpr ImageId SKY_B{2};

}  // namespace

TEST_CASE("the sky is drawn opaque from its x modulo 64 and below the view centre", "[scenery]") {
    ImageSet images;
    images[SKY_A] = make_picture(64, 3, 64, sky_pixel);
    const auto target = backend(70, 5, images);
    target->set_view_centre(pixels(100), pixels(1));
    draw(*target, driver::BlitTiledBackground{-10, 0, SKY_A});
    CHECK(picture(target->surface()) == expected(70, 5, [](std::int32_t x, std::int32_t y) {
              return y >= 1 && y <= 3 ? sky_pixel((x + 10) % 64, y - 1) : BACKGROUND;
          }));

    // A positive x starts a strip left of the buffer.
    const auto shifted = backend(70, 5, images);
    draw(*shifted, driver::BlitTiledBackground{70, 0, SKY_A});
    CHECK(picture(shifted->surface()) == expected(70, 5, [](std::int32_t x, std::int32_t y) {
              return y < 3 ? sky_pixel((x + 58) % 64, y) : BACKGROUND;
          }));
}

TEST_CASE("a sky 8 wide is widened with its rows 8 bytes apart", "[scenery]") {
    ImageSet images;
    images[SKY_A] = make_picture(
        8, 2, 10, [](std::int32_t x, std::int32_t y) { return static_cast<std::uint8_t>(1 + (x + y) % 9); });
    const auto target = backend(16, 2, images);
    draw(*target, driver::BlitTiledBackground{0, 0, SKY_A});
    // The second row is bytes 8..15: columns 8 and 9 of the first row, then
    // columns 0 to 5 of the second.
    const std::vector<std::uint8_t> second{9, 1, 2, 3, 4, 5, 6, 7};
    CHECK(picture(target->surface()) == expected(16, 2, [&](std::int32_t x, std::int32_t y) {
              return y == 0 ? static_cast<std::uint8_t>(1 + (x % 8)) : second[static_cast<std::size_t>(x % 8)];
          }));
}

TEST_CASE("a sky neither 8 nor 64 wide leaves the strips blank", "[scenery]") {
    ImageSet images;
    images[SKY_A] = make_picture(16, 2, 16, [](std::int32_t, std::int32_t) { return std::uint8_t{4}; });
    const auto target = backend(4, 3, images);
    draw(*target, driver::BlitTiledBackground{0, 0, SKY_A});
    CHECK(picture(target->surface()) == std::vector<std::string>{"....", "....", "7777"});
}

TEST_CASE("the strips keep the first sky drawn, at the current sky's height", "[scenery]") {
    ImageSet images;
    images[SKY_A] = make_picture(64, 3, 64, sky_pixel);
    images[SKY_B] = make_picture(64, 2, 64, [](std::int32_t, std::int32_t) { return std::uint8_t{5}; });
    const auto target = backend(4, 4, images);
    draw(*target, driver::BlitTiledBackground{0, 0, SKY_A});
    draw(*target, driver::FillRect{0, 0, 4, 4, BACKGROUND});
    draw(*target, driver::BlitTiledBackground{0, 0, SKY_B});
    CHECK(picture(target->surface()) ==
          expected(4, 4, [](std::int32_t x, std::int32_t y) { return y < 2 ? sky_pixel(x, y) : BACKGROUND; }));

    // A taller sky reads past the strips.
    images[SKY_B] = make_picture(64, 4, 64, sky_pixel);
    CHECK(target->draw(driver::BlitTiledBackground{0, 0, SKY_B}) == std::unexpected(RasterError::BLIT_SOURCE_OUTSIDE));
}

TEST_CASE("a restored device uploads the next sky over the strips", "[scenery]") {
    ImageSet images;
    images[SKY_A] = make_picture(64, 2, 64, sky_pixel);
    // Index 0 in a 64-wide sky leaves the strip's pixel as it was.
    images[SKY_B] = make_picture(
        64, 2, 64, [](std::int32_t x, std::int32_t) { return x == 1 ? std::uint8_t{0} : std::uint8_t{5}; });
    const auto target = backend(3, 2, images);
    draw(*target, driver::BlitTiledBackground{0, 0, SKY_A});
    target->device_restored();
    draw(*target, driver::BlitTiledBackground{0, 0, SKY_B});
    CHECK(picture(target->surface()) ==
          expected(3, 2, [](std::int32_t x, std::int32_t y) { return x == 1 ? sky_pixel(x, y) : std::uint8_t{5}; }));

    // Uploaded again from a sky of another height.
    images[SKY_B] = make_picture(64, 3, 64, sky_pixel);
    target->device_restored();
    CHECK(target->draw(driver::BlitTiledBackground{0, 0, SKY_B}) == std::unexpected(RasterError::SKY_UPLOAD_MISMATCH));
    images[SKY_B] = make_picture(64, 0, 64, sky_pixel);
    CHECK(target->draw(driver::BlitTiledBackground{0, 0, SKY_B}) == std::unexpected(RasterError::SKY_UPLOAD_MISMATCH));
}

TEST_CASE("an empty sky makes no strips and the next sky makes them", "[scenery]") {
    ImageSet images;
    images[SKY_A] = make_picture(64, 0, 64, sky_pixel);
    images[SKY_B] = make_picture(64, 1, 64, sky_pixel);
    const auto target = backend(2, 2, images);
    draw(*target, driver::BlitTiledBackground{0, 0, SKY_A});
    CHECK(picture(target->surface()) == std::vector<std::string>{"77", "77"});
    draw(*target, driver::BlitTiledBackground{0, 0, SKY_B});
    CHECK(picture(target->surface()) ==
          expected(2, 2, [](std::int32_t x, std::int32_t y) { return y == 0 ? sky_pixel(x, 0) : BACKGROUND; }));
}

TEST_CASE("only the strips on screen are drawn, each from its own rows", "[scenery]") {
    // 1030 rows: a strip of 1024 and one of 6.
    const auto tall = [](std::int32_t x, std::int32_t y) { return static_cast<std::uint8_t>(1 + ((x + y) % 9)); };
    ImageSet images;
    images[SKY_A] = make_picture(64, 1030, 64, tall);
    const auto target = backend(2, 6, images);
    draw(*target, driver::BlitTiledBackground{0, -1026, SKY_A});
    CHECK(picture(target->surface()) ==
          expected(2, 6, [&](std::int32_t x, std::int32_t y) { return y < 4 ? tall(x, y + 1026) : BACKGROUND; }));
    draw(*target, driver::BlitTiledBackground{0, -1022, SKY_A});
    CHECK(picture(target->surface()) ==
          expected(2, 6, [&](std::int32_t x, std::int32_t y) { return tall(x, y + 1022); }));

    // Below the buffer: no strip.
    const auto below = backend(2, 2, images);
    draw(*below, driver::BlitTiledBackground{0, 10, SKY_A});
    CHECK(picture(below->surface()) == std::vector<std::string>{"77", "77"});
}

TEST_CASE("an unknown sky is refused", "[scenery]") {
    const ImageSet images;
    const auto target = backend(2, 2, images);
    CHECK(target->draw(driver::BlitTiledBackground{0, 0, SKY_A}) == std::unexpected(RasterError::UNKNOWN_IMAGE));
}

TEST_CASE("a sky whose bytes end before its rows is refused", "[scenery]") {
    ImageSet images;
    images[SKY_A] = make_picture(64, 2, 64, sky_pixel);
    images[SKY_A].pixels.resize(100);
    const auto target = backend(2, 2, images);
    CHECK(target->draw(driver::BlitTiledBackground{0, 0, SKY_A}) == std::unexpected(RasterError::BLIT_SOURCE_OUTSIDE));
}

namespace {

// A landscape whose pixel is 1 + (x + y) % 9.
std::uint8_t land_pixel(std::int32_t x, std::int32_t y) { return static_cast<std::uint8_t>(1 + ((x + y) % 9)); }

driver::BlitLandscape landscape_at(std::int32_t x, std::int32_t y, std::int32_t max_height, std::uint32_t mode = 1) {
    return {.x = pixels(x), .y = pixels(y), .max_height = max_height, .mode = mode};
}

}  // namespace

TEST_CASE("the landscape's cells are a 30th and a 12th of it, at least 64 by 58", "[scenery]") {
    // 130 by 70: cells 64 by 58, three columns and two rows.
    const IndexedImage land = make_picture(130, 70, 130, land_pixel);
    const ImageSet images;
    const auto target = backend(130, 70, images);
    REQUIRE(target->build_landscape(130, 70).has_value());
    REQUIRE(target->restore_landscape({.left = 70, .top = 60, .right = 0, .bottom = 59}, land.view()).has_value());
    draw(*target, landscape_at(0, 0, 70));
    // The area touched the second column and the second row.
    CHECK(picture(target->surface()) == expected(130, 70, [](std::int32_t x, std::int32_t y) {
              return x < 128 && y >= 58 ? land_pixel(x, y) : BACKGROUND;
          }));
}

TEST_CASE("a landscape restore reports the cells it refreshes", "[scenery]") {
    const IndexedImage land = make_picture(130, 70, 130, land_pixel);
    const ImageSet images;
    const auto target = backend(130, 70, images);
    CHECK_FALSE(target->restored_landscape_area({.left = 0, .top = 0, .right = 1, .bottom = 1}).has_value());
    REQUIRE(target->build_landscape(130, 70).has_value());
    // Cells are 64 by 58: the last row of the first cell column and part of
    // the second column's cell.
    CHECK(target->restored_landscape_area({.left = 70, .top = 60, .right = 0, .bottom = 59}) ==
          wh::renderer::ClipRect{.left = 0, .top = 58, .right = 128, .bottom = 70});
    CHECK(target->restored_landscape_area({.left = 0, .top = 0, .right = 0, .bottom = 0}) ==
          wh::renderer::ClipRect{.left = 0, .top = 0, .right = 64, .bottom = 58});
    CHECK_FALSE(target->restored_landscape_area({.left = -100, .top = -100, .right = -65, .bottom = -65}).has_value());
    CHECK_FALSE(target->restored_landscape_area({.left = 0, .top = -100, .right = 1, .bottom = -65}).has_value());
}

TEST_CASE("cell sides are rounded down to a multiple of 8 and kept to 1024", "[scenery]") {
    // 2250 wide: 75, rounded to 72.
    const IndexedImage land = make_picture(2250, 1, 2250, land_pixel);
    const ImageSet images;
    const auto target = backend(4, 1, images);
    REQUIRE(target->build_landscape(2250, 1).has_value());
    REQUIRE(target->restore_landscape({.left = 72, .top = 0, .right = 72, .bottom = 0}, land.view()).has_value());
    draw(*target, landscape_at(-70, 0, 1));
    CHECK(picture(target->surface()) ==
          expected(4, 1, [](std::int32_t x, std::int32_t) { return x < 2 ? BACKGROUND : land_pixel(x + 70, 0); }));

    // 31000 wide: 1032, kept to 1024.
    const IndexedImage wide = make_picture(31000, 1, 31000, land_pixel);
    REQUIRE(target->build_landscape(31000, 1).has_value());
    REQUIRE(target->restore_landscape({.left = 1030, .top = 0, .right = 1030, .bottom = 0}, wide.view()).has_value());
    draw(*target, driver::FillRect{0, 0, 4, 1, BACKGROUND});
    draw(*target, landscape_at(-1022, 0, 1));
    CHECK(picture(target->surface()) ==
          expected(4, 1, [](std::int32_t x, std::int32_t) { return x < 2 ? BACKGROUND : land_pixel(x + 1022, 0); }));

    // 12400 high: 1033, rounded to 1032, kept to 1024.
    const IndexedImage high = make_picture(1, 12400, 1, land_pixel);
    const auto column = backend(1, 4, images);
    REQUIRE(column->build_landscape(1, 12400).has_value());
    REQUIRE(column->restore_landscape({.left = 0, .top = 1030, .right = 0, .bottom = 1030}, high.view()).has_value());
    draw(*column, landscape_at(0, -1022, 12400));
    CHECK(picture(column->surface()) ==
          expected(1, 4, [](std::int32_t, std::int32_t y) { return y < 2 ? BACKGROUND : land_pixel(0, y + 1022); }));
}

TEST_CASE("the landscape is drawn down to its height limit, keyed or copied", "[scenery]") {
    const IndexedImage land = make_picture(
        4, 4, 4, [](std::int32_t x, std::int32_t y) { return x == 1 ? std::uint8_t{0} : land_pixel(x, y); });
    const ImageSet images;
    const auto target = backend(5, 5, images);
    target->set_view_centre(pixels(1), pixels(0));
    REQUIRE(target->build_landscape(4, 4).has_value());
    REQUIRE(target->restore_landscape({.left = -50, .top = -50, .right = 500, .bottom = 500}, land.view()).has_value());
    draw(*target, landscape_at(0, 1, 2));
    CHECK(picture(target->surface()) == expected(5, 5, [&](std::int32_t x, std::int32_t y) {
              const bool drawn = x >= 1 && y >= 1 && y < 3 && x != 2;
              return drawn ? land_pixel(x - 1, y - 1) : BACKGROUND;
          }));

    // Copied with bit 20; the limit is kept to the landscape's height.
    const auto copied = backend(5, 5, images);
    REQUIRE(copied->build_landscape(4, 4).has_value());
    REQUIRE(copied->restore_landscape({.left = 0, .top = 0, .right = 3, .bottom = 3}, land.view()).has_value());
    draw(*copied, landscape_at(0, 0, 100, 0x100001));
    CHECK(picture(copied->surface()) == expected(5, 5, [&](std::int32_t x, std::int32_t y) {
              return x < 4 && y < 4 ? *land.view().at(x, y) : BACKGROUND;
          }));

    // No limit, another grid: nothing.
    const auto untouched = backend(2, 2, images);
    REQUIRE(untouched->build_landscape(4, 4).has_value());
    REQUIRE(untouched->restore_landscape({.left = 0, .top = 0, .right = 3, .bottom = 3}, land.view()).has_value());
    draw(*untouched, landscape_at(0, 0, 0));
    draw(*untouched, landscape_at(0, 0, 4, 2));
    CHECK(picture(untouched->surface()) == std::vector<std::string>{"77", "77"});
}

TEST_CASE("the landscape before its cells are made, and its faults", "[scenery]") {
    const IndexedImage land = make_picture(4, 4, 4, land_pixel);
    const ImageSet images;
    const auto target = backend(2, 2, images);
    REQUIRE(target->restore_landscape({.left = 0, .top = 0, .right = 3, .bottom = 3}, land.view()).has_value());
    draw(*target, landscape_at(0, 0, 4));
    CHECK(picture(target->surface()) == std::vector<std::string>{"77", "77"});

    CHECK(target->build_landscape(-1, 4) == std::unexpected(RasterError::NEGATIVE_LANDSCAPE));
    CHECK(target->build_landscape(4, -1) == std::unexpected(RasterError::NEGATIVE_LANDSCAPE));
    // A landscape picture smaller than the region.
    REQUIRE(target->build_landscape(8, 4).has_value());
    CHECK(target->restore_landscape({.left = 0, .top = 0, .right = 0, .bottom = 0}, land.view()) ==
          std::unexpected(RasterError::BLIT_SOURCE_OUTSIDE));

    // An empty region has one cell and draws nothing.
    REQUIRE(target->build_landscape(0, 0).has_value());
    REQUIRE(target->restore_landscape({.left = 0, .top = 0, .right = 0, .bottom = 0}, land.view()).has_value());
    draw(*target, landscape_at(0, 0, 4));
    CHECK(picture(target->surface()) == std::vector<std::string>{"77", "77"});
}
