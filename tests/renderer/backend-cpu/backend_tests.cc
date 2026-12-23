// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::cpu::Backend: its own back buffer or the caller's, moved to
// another buffer, every write copied to a second raster, and the driver's
// settings, a restored device and the landscape passed through.
#include <wh/renderer/cpu/backend.hh>
#include <wh/renderer/cpu/surface_raster.hh>
#include <wh/renderer/driver/sprite_set.hh>

#include <support/picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

using wh::math::Fixed;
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

// Picture 5: 4 by 2, 1 0 2 3 / 4 5 0 6.
const wh::renderer::ImageSet& picture_five() {
    static const wh::renderer::ImageSet IMAGES{
        {wh::renderer::ImageId{5}, {.width = 4, .height = 2, .stride = 4, .pixels = {1, 0, 2, 3, 4, 5, 0, 6}}}};
    return IMAGES;
}

// Picture 5 centred on (4, 4): its rows land on rows 3 and 4 from column 2.
driver::DrawImage drawn_five(std::uint32_t flags) {
    return {.x = pixels(4),
            .y = pixels(4),
            .image = wh::renderer::ImageId{5},
            .source_left = 0,
            .source_top = 0,
            .source_right = 4,
            .source_bottom = 2,
            .blit_flags = flags};
}

}  // namespace

TEST_CASE("a backend can draw on pixels the caller owns, rows a stride apart", "[backend]") {
    std::vector<std::uint8_t> pixels(std::size_t{4} * 3, 9);
    Backend backend(wh::renderer::IndexedSurface(3, 3, 4, pixels), no_sprites(), no_images());
    CHECK(backend.surface().stride() == 4);
    draw(backend, driver::FillRect{0, 1, 3, 2, 5});
    // The fourth byte of each row lies outside the surface and stays.
    CHECK(pixels == std::vector<std::uint8_t>{9, 9, 9, 9, 5, 5, 5, 9, 9, 9, 9, 9});
    CHECK(picture(backend.surface()) == std::vector<std::string>{"999", "555", "999"});
}

TEST_CASE("a backend retargeted to another buffer keeps its view centre", "[backend]") {
    std::vector<std::uint8_t> first(4, 0);
    std::vector<std::uint8_t> second(4, 0);
    Backend backend(wh::renderer::IndexedSurface(2, 2, 2, first), no_sprites(), no_images());
    backend.set_view_centre(pixels(1), pixels(1));
    backend.retarget(wh::renderer::IndexedSurface(2, 2, 2, second));
    draw(backend, driver::FillRect{-1, -1, 0, 0, 3});
    CHECK(first == std::vector<std::uint8_t>{0, 0, 0, 0});
    CHECK(second == std::vector<std::uint8_t>{3, 0, 0, 0});
}

TEST_CASE("a backend makes every write again on the raster it copies to", "[backend]") {
    wh::renderer::IndexedSurface copied(3, 3);
    wh::renderer::cpu::SurfaceRaster copy(copied);
    Backend backend(3, 3, no_sprites(), no_images(), &copy);
    draw(backend, driver::FillRect{0, 1, 3, 2, 5});
    CHECK(picture(backend.surface()) == std::vector<std::string>{"...", "555", "..."});
    CHECK(picture(copied) == picture(backend.surface()));
}

TEST_CASE("a backend starts with its view centre at the origin and its clip the whole buffer", "[backend]") {
    Backend backend(3, 2, no_sprites(), no_images());
    CHECK(picture(backend.surface()) == std::vector<std::string>{"...", "..."});
    draw(backend, driver::FillRect{0, 0, 1, 1, 5});
    CHECK(picture(backend.surface()) == std::vector<std::string>{"5..", "..."});
    draw(backend, driver::FillRect{-10, -10, 10, 10, 4});
    CHECK(picture(backend.surface()) == std::vector<std::string>{"444", "444"});
}

TEST_CASE("a backend passes the clip rectangle to its driver", "[backend]") {
    Backend backend(4, 4, no_sprites(), no_images());
    backend.set_clip_rect(pixels(1), pixels(1), pixels(3), pixels(3));
    draw(backend, driver::FillRect{0, 0, 4, 4, 2});
    CHECK(picture(backend.surface()) == std::vector<std::string>{"....", ".22.", ".22.", "...."});
}

TEST_CASE("a backend passes the blend tables and the frame toggle to its driver", "[backend]") {
    wh::renderer::BlendTable gamma{};
    wh::renderer::BlendTable linear{};

    for (std::size_t source = 0; source < 256; ++source) {
        gamma[source] = static_cast<std::uint8_t>(source + 100);
        linear[source] = static_cast<std::uint8_t>(source + 200);
    }

    Backend blended(10, 8, no_sprites(), picture_five());
    blended.set_blend_tables(gamma, linear, 0);
    draw(blended, drawn_five(0x200000U));
    CHECK(blended.surface().at(2, 3) == 101);

    // The dither's even half, moved to the odd half by the frame toggle.
    Backend even(10, 8, no_sprites(), picture_five());
    draw(even, drawn_five(0x8000000U));
    CHECK(picture(even.surface())[3] == "..1.2.....");
    Backend toggled(10, 8, no_sprites(), picture_five());
    toggled.set_frame_toggle(1);
    draw(toggled, drawn_five(0x8000000U));
    CHECK(picture(toggled.surface())[3] == ".....3....");
}

TEST_CASE("a backend passes a restored device to its driver, which uploads the next sky", "[backend]") {
    constexpr wh::renderer::ImageId FIRST{1};
    constexpr wh::renderer::ImageId SECOND{2};
    constexpr std::int32_t SKY_WIDTH = 64;
    std::vector<std::uint8_t> holed(std::size_t{SKY_WIDTH}, 5);
    holed[1] = 0;
    wh::renderer::ImageSet skies;
    skies[FIRST] = {.width = SKY_WIDTH,
                    .height = 1,
                    .stride = SKY_WIDTH,
                    .pixels = std::vector<std::uint8_t>(std::size_t{SKY_WIDTH}, 3)};
    skies[SECOND] = {.width = SKY_WIDTH, .height = 1, .stride = SKY_WIDTH, .pixels = holed};
    Backend backend(3, 1, no_sprites(), skies);
    draw(backend, driver::BlitTiledBackground{0, 0, FIRST});
    backend.device_restored();
    draw(backend, driver::BlitTiledBackground{0, 0, SECOND});
    // The second sky's index 0 leaves the first sky's pixel in the strip.
    CHECK(picture(backend.surface()) == std::vector<std::string>{"535"});
}

TEST_CASE("a backend builds, restores and draws the landscape's cells through its driver", "[backend]") {
    Backend backend(5, 5, no_sprites(), no_images());
    const std::vector<std::uint8_t> land(std::size_t{4} * 4, 7);
    const wh::renderer::ImageView view{.width = 4, .height = 4, .stride = 4, .pixels = land};
    CHECK(backend.restore_landscape({.left = 0, .top = 0, .right = 3, .bottom = 3}, view).has_value());
    REQUIRE(backend.build_landscape(4, 4).has_value());
    CHECK(backend.restored_landscape_area({.left = 0, .top = 0, .right = 3, .bottom = 3}) ==
          wh::renderer::ClipRect{.left = 0, .top = 0, .right = 4, .bottom = 4});
    REQUIRE(backend.restore_landscape({.left = 0, .top = 0, .right = 3, .bottom = 3}, view).has_value());
    // Copied (bit 20), down to the landscape's height.
    draw(backend, driver::BlitLandscape{.x = pixels(0), .y = pixels(0), .max_height = 100, .mode = 0x100001U});
    CHECK(picture(backend.surface()) == std::vector<std::string>{"7777.", "7777.", "7777.", "7777.", "....."});
    CHECK(backend.build_landscape(-1, 4) == std::unexpected(wh::renderer::RasterError::NEGATIVE_LANDSCAPE));
}
