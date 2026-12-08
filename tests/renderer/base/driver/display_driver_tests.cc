// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::DisplayDriver, drawn by the CPU backend: its view centre and
// clip rectangle, FillRect's clipping and its faults, and the lines and the
// dot drawn through the driver's slots.
#include <wh/renderer/cpu/backend.hh>
#include <wh/renderer/driver/sprite_set.hh>

#include <support/picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

using wh::math::Fixed;
using wh::renderer::RasterError;
using wh::renderer::cpu::Backend;
using wh::renderer::testing::picture;
namespace driver = wh::renderer::driver;

namespace {

constexpr Fixed pixels(std::int32_t value) { return Fixed::from_int(value); }

void draw(Backend& backend, const driver::Call& call) { REQUIRE(backend.draw(call).has_value()); }

const wh::renderer::SpriteSet& no_sprites() {
    static const wh::renderer::SpriteSet SPRITES;
    return SPRITES;
}

const wh::renderer::ImageSet& no_images() {
    static const wh::renderer::ImageSet IMAGES;
    return IMAGES;
}

}  // namespace

TEST_CASE("a fill is moved by the view centre and clipped to the clip rectangle", "[driver]") {
    Backend backend(6, 4, no_sprites(), no_images());
    backend.set_view_centre(pixels(1), pixels(1));
    draw(backend, driver::FillRect{0, 0, 2, 2, 3});
    CHECK(picture(backend.surface()) == std::vector<std::string>{"......", ".33...", ".33...", "......"});

    backend.set_clip_rect(pixels(2), pixels(0), pixels(5), pixels(2));
    draw(backend, driver::FillRect{-10, -10, 10, 10, 4});
    CHECK(picture(backend.surface()) == std::vector<std::string>{"..444.", ".3444.", ".33...", "......"});
}

TEST_CASE("the clip rectangle is kept inside the buffer", "[driver]") {
    Backend backend(4, 3, no_sprites(), no_images());
    backend.set_clip_rect(pixels(-5), pixels(-5), pixels(50), pixels(50));
    CHECK(backend.surface().clip() == wh::renderer::ClipRect{0, 0, 4, 3});
    // Its fraction is dropped toward minus infinity.
    backend.set_clip_rect(Fixed::from_raw(0x18000), Fixed::from_raw(0x8000), Fixed::from_raw(0x2FFFF), pixels(2));
    CHECK(backend.surface().clip() == wh::renderer::ClipRect{1, 0, 2, 2});
}

TEST_CASE("unbounded edges fill the whole clip rectangle", "[driver]") {
    Backend backend(3, 2, no_sprites(), no_images());
    backend.set_view_centre(pixels(100), pixels(-100));
    draw(backend, driver::FillRect{-0x8000, -0x8000, 0x7FFF, 0x7FFF, 9});
    CHECK(picture(backend.surface()) == std::vector<std::string>{"999", "999"});
}

TEST_CASE("a fill wholly outside the clip rectangle changes nothing", "[driver]") {
    Backend backend(4, 4, no_sprites(), no_images());
    backend.set_clip_rect(pixels(1), pixels(1), pixels(3), pixels(3));
    draw(backend, driver::FillRect{0, 0, 1, 4, 1});
    draw(backend, driver::FillRect{0, 0, 4, 1, 1});
    draw(backend, driver::FillRect{3, 0, 4, 4, 1});
    draw(backend, driver::FillRect{0, 3, 4, 4, 1});
    CHECK(picture(backend.surface()) == std::vector<std::string>{"....", "....", "....", "...."});
}

TEST_CASE("an inverted fill is WA.exe's runaway memset unless it has no rows", "[driver]") {
    Backend backend(4, 4, no_sprites(), no_images());
    CHECK(backend.draw(driver::FillRect{3, 0, 1, 2, 1}) == std::unexpected(RasterError::INVERTED_FILL));
    CHECK(backend.draw(driver::FillRect{3, 2, 1, 2, 1}).has_value());
    CHECK(backend.draw(driver::FillRect{3, 3, 1, 1, 1}).has_value());
    CHECK(backend.draw(driver::FillRect{2, 0, 2, 4, 1}).has_value());
    CHECK(picture(backend.surface()) == std::vector<std::string>{"....", "....", "....", "...."});
}

TEST_CASE("lines are moved by the view centre", "[driver]") {
    Backend backend(6, 4, no_sprites(), no_images());
    backend.set_view_centre(pixels(1), pixels(1));
    draw(backend, driver::DrawLine{pixels(0), pixels(0), pixels(2), pixels(0), 2});
    CHECK(picture(backend.surface()) == std::vector<std::string>{"......", ".222..", "......", "......"});
}

TEST_CASE("a two-colour line takes its core from colour a and its outline from b", "[driver]") {
    Backend backend(5, 5, no_sprites(), no_images());
    backend.set_view_centre(pixels(1), pixels(1));
    draw(backend, driver::DrawTwoColourLine{pixels(0), pixels(1), pixels(1), pixels(1), 5, 6});
    CHECK(picture(backend.surface()) == std::vector<std::string>{".66..", "6556.", "6556.", ".66..", "....."});
}

TEST_CASE("an outlined dot is its ring, then its core", "[driver]") {
    Backend backend(6, 6, no_sprites(), no_images());
    backend.set_view_centre(pixels(1), pixels(1));
    draw(backend, driver::DrawOutlinedDot{1, 1, 5, 6});
    CHECK(picture(backend.surface()) ==
          std::vector<std::string>{"......", "..66..", ".6556.", ".6556.", "..66..", "......"});
}

TEST_CASE("line faults are reported as WA.exe's", "[driver]") {
    Backend backend(4, 4, no_sprites(), no_images());
    CHECK(backend.draw(driver::DrawLine{Fixed::from_raw(INT32_MIN), Fixed{}, Fixed::from_raw(INT32_MAX), Fixed{}, 1}) ==
          std::unexpected(RasterError::LINE_DIVIDE_FAULT));
    CHECK(backend.draw(driver::DrawTwoColourLine{Fixed::from_raw(INT32_MIN), pixels(1), Fixed::from_raw(INT32_MAX),
                                                 pixels(1), 1, 2}) == std::unexpected(RasterError::LINE_DIVIDE_FAULT));
}

TEST_CASE("a tee makes each write on both rasters, and the first answers", "[driver]") {
    wh::renderer::IndexedSurface first(4, 3);
    wh::renderer::IndexedSurface second(5, 4);
    wh::renderer::cpu::SurfaceRaster first_raster(first);
    wh::renderer::cpu::SurfaceRaster second_raster(second);
    wh::renderer::TeeRaster tee(first_raster, second_raster);
    CHECK(tee.width() == 4);
    CHECK(tee.height() == 3);
    tee.set_clip({.left = 0, .top = 0, .right = 4, .bottom = 3});
    CHECK(tee.clip() == wh::renderer::ClipRect{.left = 0, .top = 0, .right = 4, .bottom = 3});
    CHECK(second.clip() == tee.clip());
    tee.put_pixel(0, 0, 7);
    tee.fill({.left = 1, .top = 1, .right = 3, .bottom = 2}, 3);
    const std::array<std::uint8_t, 4> bytes{0, 4, 5, 6};
    const wh::renderer::ImageView view{.width = 2, .height = 2, .stride = 2, .pixels = bytes};
    CHECK(tee.blit({.x = 2, .y = 2, .width = 2, .height = 1, .source = view}).has_value());
    tee.dither({.x = 0, .y = 1, .width = 2, .height = 2, .source = view}, 1);
    CHECK(tee.blit_surface({.source = view, .x = 0, .y = 2, .width = 2, .height = 1}));
    // The second's extra column and row stay 0.
    const auto first_rows = picture(first);
    const auto second_rows = picture(second);
    for (std::size_t row = 0; row < first_rows.size(); ++row) {
        CHECK(second_rows.at(row).substr(0, 4) == first_rows.at(row));
    }

    CHECK(first_rows != std::vector<std::string>{"....", "....", "...."});
}
