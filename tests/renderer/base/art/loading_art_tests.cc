// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's loading screen: the CD icon's warm-up and the calls that
// draw the loading's progress.
#include <wh/renderer/art/loading_art.hh>

#include <support/sprite_record.hh>
#include <support/test_archive.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <variant>
#include <vector>

using wh::assets::Rgb;
using wh::renderer::SpriteKind;
using wh::renderer::testing::FrameRecord;
using wh::renderer::testing::sprite_record;
using wh::renderer::testing::test_archive;

namespace {

std::vector<std::uint8_t> icon() {
    return sprite_record(2, 1, {FrameRecord{.right = 2, .bottom = 1, .pixels = {1, 2}}});
}

}  // namespace

TEST_CASE("the loading art is cdrom.spr as sprite 1, in its own colours and the display's white", "[loading-art]") {
    const auto gfx = test_archive({{.name = "cdrom.spr", .record = icon()}});
    const auto art = wh::renderer::build_loading_art(gfx);
    REQUIRE(art.has_value());
    CHECK(art->sprites->kind(1) == SpriteKind::STATIC);
    CHECK(art->palette.at(wh::assets::FULL_REGISTRY_INDEX) == Rgb{0xFF, 0xFF, 0xFF});
    // The record's first two colours, which its pixels use.
    // count_if, not count: with clang-cl, MSVC's library does not build a
    // count of three-byte values.
    const auto count = [&art](Rgb colour) {
        return std::ranges::count_if(art->palette, [colour](Rgb entry) { return entry == colour; });
    };
    CHECK(count(Rgb{1, 7, 13}) == 1);
    CHECK(count(Rgb{2, 14, 26}) == 1);
}

TEST_CASE("an archive without cdrom.spr has no icon; one that doesn't read fails", "[loading-art]") {
    const auto gfx = test_archive({});
    const auto art = wh::renderer::build_loading_art(gfx);
    REQUIRE(art.has_value());
    CHECK(art->sprites->kind(1) == SpriteKind::NONE);

    const auto broken = test_archive({{.name = "cdrom.spr", .record = {1, 2, 3, 4}}});
    CHECK_FALSE(wh::renderer::build_loading_art(broken).has_value());
}

TEST_CASE("the loading screen clears the display to colour 0 and draws the icon 48 above the middle", "[loading-art]") {
    namespace driver = wh::renderer::driver;
    const auto calls = wh::renderer::loading_screen_calls(640, 480, 0x8000);
    CHECK(std::get<driver::FillRect>(calls[0]) ==
          driver::FillRect{.left = -640, .top = -480, .right = 320, .bottom = 240, .colour = 0});
    CHECK(std::get<driver::DrawSprite>(calls[1]) ==
          driver::DrawSprite{
              .x = wh::math::Fixed::from_int(0), .y = wh::math::Fixed::from_int(-48), .sprite = 1, .phase = 0x8000});
}
