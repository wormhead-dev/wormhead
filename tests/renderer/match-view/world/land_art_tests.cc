// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's land art: masks that carve, rim and clear it, the
// crater's stencils and circles, cut shapes and the water's row.
#include <wh/renderer/match_view/world/land_art.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

using wh::renderer::IndexedSurface;
using wh::renderer::match_view::BitPicture;
using wh::renderer::match_view::CraterRules;
using wh::renderer::match_view::LandArt;
using wh::renderer::match_view::LandEdit;
using wh::renderer::match_view::LandRect;

namespace {

// A 64 by 48 land, all solid and shown, art 9, soil showing its column.
struct Land {
    Land() : art(64, 48), collision(64, 48), display(64, 48), soil(wh::renderer::match_view::SOIL_BYTES) {
        for (std::int32_t y = 0; y < 48; ++y) {
            for (std::int32_t x = 0; x < 64; ++x) {
                art.put_pixel(x, y, 9);
                collision.plane().set(x, y, true);
                display.plane().set(x, y, true);
            }
        }

        for (std::size_t at = 0; at < soil.size(); ++at) {
            soil[at] = static_cast<std::uint8_t>(100 + (at % 256 % 50));
        }
    }

    LandArt view() {
        return {.art = &art,
                .collision = collision.plane(),
                .display = display.plane(),
                .soil = soil,
                .rim = 7,
                .width = 64,
                .height = 48};
    }

    IndexedSurface art;
    BitPicture collision;
    BitPicture display;
    std::vector<std::uint8_t> soil;
};

// A 4 by 3 mask, all set but its top left.
BitPicture block() {
    BitPicture mask(4, 3);

    for (std::int32_t y = 0; y < 3; ++y) {
        for (std::int32_t x = 0; x < 4; ++x) {
            mask.plane().set(x, y, x != 0 || y != 0);
        }
    }

    return mask;
}

}  // namespace

TEST_CASE("bit pictures keep a bit a pixel, lowest first, in whole words", "[world][land]") {
    BitPicture picture(9, 2);
    CHECK(picture.plane().stride == 4);
    picture.plane().set(8, 1, true);
    CHECK(picture.mask().bytes[(1 * 4) + 1] == 1);
    CHECK(picture.mask().at(8, 1));
    CHECK(picture.plane().at(8, 1));
    picture.plane().set(8, 1, false);
    CHECK_FALSE(picture.mask().at(8, 1));
    BitPicture wide(40, 1);
    CHECK(wide.plane().stride == 8);
}

TEST_CASE("a filled circle covers |dx| below the root of r(r + 1) - k(k + 1)", "[world][land]") {
    BitPicture disc(11, 11);
    disc.fill_circle(true, 5, 5, 3);
    // Row 0: half width floor(sqrt(12)) = 3; row 2: floor(sqrt(6)) = 2.
    CHECK(disc.mask().at(3, 5));
    CHECK(disc.mask().at(7, 5));
    CHECK_FALSE(disc.mask().at(2, 5));
    CHECK(disc.mask().at(4, 7));
    CHECK_FALSE(disc.mask().at(3, 7));
    CHECK_FALSE(disc.mask().at(5, 8));
    disc.fill_circle(false, 5, 5, 1);
    CHECK_FALSE(disc.mask().at(5, 5));
    // Clipped to the picture; nothing for radius 0.
    disc.fill_circle(true, 0, 0, 3);
    CHECK(disc.mask().at(0, 0));
    disc.fill_circle(true, 10, 10, 0);
    CHECK_FALSE(disc.mask().at(10, 10));
    disc.fill_circle(true, 10, 10, 2);
    CHECK(disc.mask().at(10, 10));
    CHECK(disc.mask().at(9, 9));
}

TEST_CASE("a mask carves to the soil, rims what is left and clears", "[world][land]") {
    Land land;
    LandArt art = land.view();
    const BitPicture mask = block();
    REQUIRE(wh::renderer::match_view::edit_land(art, mask.mask(), 10, 20, LandEdit::CARVE));
    CHECK(land.art.at(10, 20) == 9);  // its clear corner
    CHECK(land.art.at(11, 20) == 100 + 11);
    CHECK_FALSE(land.collision.mask().at(11, 20));
    CHECK(land.collision.mask().at(10, 20));

    land.display.plane().set(12, 21, false);
    REQUIRE(wh::renderer::match_view::edit_land(art, mask.mask(), 10, 20, LandEdit::CARVE));
    CHECK(land.art.at(12, 21) == 0);

    BitPicture wider(6, 3);

    for (std::int32_t x = 0; x < 6; ++x) {
        wider.plane().set(x, 1, true);
    }

    REQUIRE(wh::renderer::match_view::edit_land(art, wider.mask(), 9, 20, LandEdit::RIM));
    CHECK(land.art.at(9, 21) == 7);
    CHECK(land.art.at(11, 21) == 100 + 11);  // carved already: no rim
    CHECK(land.art.at(14, 21) == 7);

    REQUIRE(wh::renderer::match_view::edit_land(art, mask.mask(), 30, 30, LandEdit::CLEAR));
    CHECK(land.art.at(31, 30) == 0);
    CHECK_FALSE(land.display.mask().at(31, 30));
    CHECK(land.collision.mask().at(31, 30));
}

TEST_CASE("an edit stays inside the clip and fails outside it", "[world][land]") {
    Land land;
    LandArt art = land.view();
    art.clip_left = 8;
    art.clip_top = 4;
    const BitPicture mask = block();
    CHECK_FALSE(wh::renderer::match_view::edit_land(art, mask.mask(), 64, 0, LandEdit::CLEAR));
    CHECK_FALSE(wh::renderer::match_view::edit_land(art, mask.mask(), 4, 0, LandEdit::CLEAR));
    CHECK_FALSE(wh::renderer::match_view::edit_land(art, mask.mask(), 10, 48, LandEdit::CLEAR));
    CHECK_FALSE(wh::renderer::match_view::edit_land(art, mask.mask(), 10, 1, LandEdit::CLEAR));
    REQUIRE(wh::renderer::match_view::edit_land(art, mask.mask(), 6, 3, LandEdit::CLEAR));
    CHECK(land.art.at(7, 3) == 9);
    CHECK(land.art.at(8, 4) == 0);
    CHECK(land.art.at(9, 4) == 0);
    REQUIRE(wh::renderer::match_view::edit_land(art, mask.mask(), 62, 46, LandEdit::CLEAR));
    CHECK(land.art.at(63, 47) == 0);
    BitPicture empty(0, 3);
    CHECK_FALSE(wh::renderer::match_view::edit_land(art, empty.mask(), 20, 20, LandEdit::CLEAR));
    BitPicture flat(3, 0);
    CHECK_FALSE(wh::renderer::match_view::edit_land(art, flat.mask(), 20, 20, LandEdit::CLEAR));
}

TEST_CASE("team colours edit the recoloured art alongside", "[world][land]") {
    Land land;
    IndexedSurface layer(64, 48);
    std::vector<std::uint8_t> layer_soil(wh::renderer::match_view::SOIL_BYTES, 55);
    LandArt art = land.view();
    art.layer_art = &layer;
    art.layer_soil = layer_soil;
    art.layer_rim = 33;
    const BitPicture mask = block();
    REQUIRE(wh::renderer::match_view::edit_land(art, mask.mask(), 0, 0, LandEdit::CARVE));
    CHECK(layer.at(1, 0) == 55);
    land.display.plane().set(2, 0, false);
    REQUIRE(wh::renderer::match_view::edit_land(art, mask.mask(), 0, 0, LandEdit::CARVE));
    CHECK(layer.at(2, 0) == 0);
    REQUIRE(wh::renderer::match_view::edit_land(art, mask.mask(), 3, 0, LandEdit::RIM));
    CHECK(layer.at(4, 0) == 33);
    layer.put_pixel(20, 20, 4);
    REQUIRE(wh::renderer::match_view::edit_land(art, mask.mask(), 19, 20, LandEdit::CLEAR));
    CHECK(layer.at(20, 20) == 0);
}

TEST_CASE("the crater stencils grow by size class", "[world][land]") {
    const auto stencils = wh::renderer::match_view::make_crater_stencils();
    REQUIRE(stencils.discs.size() == 16);
    CHECK(stencils.discs[0].width() == 23);
    CHECK(stencils.discs[15].width() == 211);
    CHECK(stencils.discs[0].mask().at(11, 11));
    CHECK(stencils.discs[0].mask().at(16, 11));
    CHECK_FALSE(stencils.discs[0].mask().at(17, 11));
    CHECK(stencils.rings[0].mask().at(17, 11));
    CHECK_FALSE(stencils.rings[0].mask().at(11, 11));
}

TEST_CASE("a crater carves its stencil and rims it, a large one clearing inside", "[world][land]") {
    const auto stencils = wh::renderer::match_view::make_crater_stencils();
    Land land;
    LandArt art = land.view();
    const CraterRules rules{.logic_version = 500};
    const auto small = wh::renderer::match_view::carve_crater(art, stencils, 10, 32, 24, rules);
    // Class 1: a disc of 12 in a picture of 35.
    CHECK(small == LandRect{.left = 15, .top = 7, .right = 50, .bottom = 42});
    CHECK_FALSE(land.collision.mask().at(32, 24));
    CHECK(land.art.at(32, 24) == 100 + 32);
    CHECK(land.art.at(32 + 12, 24) == 7);
    CHECK(land.art.at(32 + 17, 24) == 9);

    Land wide;
    art = wide.view();
    static_cast<void>(wh::renderer::match_view::carve_crater(art, stencils, 80, 32, 24, rules));
    CHECK(wide.art.at(32, 24) == 0);  // the background cleared inside
    CHECK_FALSE(wide.display.mask().at(32, 24));
    Land kept;
    art = kept.view();
    static_cast<void>(wh::renderer::match_view::carve_crater(art, stencils, 80, 32, 24,
                                                             {.logic_version = 500, .keep_background = true}));
    CHECK(kept.art.at(32, 24) == 100 + 32);

    Land negative;
    art = negative.view();
    const auto from_zero = wh::renderer::match_view::carve_crater(art, stencils, -5, 32, 24, rules);
    CHECK(from_zero.value_or(LandRect{}).right == 32 + 12);
    art.frozen = true;
    CHECK(wh::renderer::match_view::carve_crater(art, stencils, 10, 32, 24, rules) == std::nullopt);
}

TEST_CASE("past 100 a crater cuts its own circle, from logic version 6", "[world][land]") {
    const auto stencils = wh::renderer::match_view::make_crater_stencils();
    Land land;
    LandArt art = land.view();
    const auto circle = wh::renderer::match_view::carve_crater(art, stencils, 300, 32, 24, {.logic_version = 6});
    CHECK(circle == LandRect{.left = 32 - 205, .top = 24 - 205, .right = 32 + 206, .bottom = 24 + 206});
    CHECK(land.art.at(0, 0) == 0);
    Land kept;
    art = kept.view();
    static_cast<void>(wh::renderer::match_view::carve_crater(art, stencils, 120, 0, 0,
                                                             {.logic_version = 6, .keep_background = true}));
    CHECK(kept.art.at(63, 47) == 100 + 13);
    Land old;
    art = old.view();
    const auto capped = wh::renderer::match_view::carve_crater(art, stencils, 300, 32, 24, {.logic_version = 5});
    CHECK(capped.value_or(LandRect{}).right == 32 + 106);
}

TEST_CASE("a cut shape carves its mask and rims its grown one", "[world][land]") {
    Land land;
    LandArt art = land.view();
    const BitPicture exact = block();
    BitPicture grown(4, 3);
    grown.plane().set(0, 0, true);
    const wh::renderer::match_view::LandShape shape{
        .exact = exact.mask(), .grown = grown.mask(), .width = 6, .height = 5, .hot_x = 1, .hot_y = 2};
    CHECK(wh::renderer::match_view::cut_land(art, shape, 20, 20) ==
          LandRect{.left = 19, .top = 18, .right = 25, .bottom = 23});
    CHECK(land.art.at(20, 18) == 100 + 20);
    CHECK(land.art.at(19, 18) == 7);
    art.frozen = true;
    const wh::renderer::match_view::LandShape bare{.exact = exact.mask(), .width = 4, .height = 3};
    CHECK(wh::renderer::match_view::cut_land(art, bare, 40, 40).right == 44);
    CHECK(land.art.at(41, 40) == 9);
    art.frozen = false;
    static_cast<void>(wh::renderer::match_view::cut_land(art, bare, 40, 40));
    CHECK(land.art.at(41, 40) == 100 + 41);
}

TEST_CASE("the rising water clears its row of art and land", "[world][land]") {
    Land land;
    IndexedSurface layer(64, 48);
    layer.put_pixel(5, 40, 3);
    LandArt art = land.view();
    art.layer_art = &layer;
    CHECK(wh::renderer::match_view::flood_land_row(art, 40) ==
          LandRect{.left = 0, .top = 40, .right = 64, .bottom = 41});
    CHECK(land.art.at(5, 40) == 0);
    CHECK(layer.at(5, 40) == 0);
    CHECK_FALSE(land.collision.mask().at(63, 40));
    CHECK(land.collision.mask().at(63, 41));
    art.layer_art = nullptr;
    CHECK(wh::renderer::match_view::flood_land_row(art, 60).top == 60);
    CHECK(wh::renderer::match_view::flood_land_row(art, -1).top == -1);
}

TEST_CASE("the zone's columns are cut from both arts and both masks, inside the clip", "[world][land]") {
    Land land;
    IndexedSurface layer(64, 48);
    layer.put_pixel(20, 10, 3);
    LandArt art = land.view();
    art.layer_art = &layer;
    art.clip_left = 8;
    art.clip_top = 4;
    art.frozen = true;
    CHECK(wh::renderer::match_view::cut_land_columns(art, 0, 24) ==
          LandRect{.left = 8, .top = 4, .right = 24, .bottom = 48});
    CHECK(land.art.at(8, 4) == 0);
    CHECK(land.art.at(23, 47) == 0);
    CHECK(layer.at(20, 10) == 0);
    CHECK_FALSE(land.collision.mask().at(8, 4));
    CHECK_FALSE(land.display.mask().at(23, 47));
    // Left of the clip, above it and right of the columns, the land stays.
    CHECK(land.art.at(7, 10) == 9);
    CHECK(land.collision.mask().at(10, 3));
    CHECK(land.display.mask().at(24, 10));

    // Columns past the land's edge reach only to it; none inside the clip,
    // nothing.
    art.layer_art = nullptr;
    CHECK(wh::renderer::match_view::cut_land_columns(art, 60, 90) ==
          LandRect{.left = 60, .top = 4, .right = 64, .bottom = 48});
    CHECK_FALSE(land.collision.mask().at(63, 40));
    CHECK_FALSE(wh::renderer::match_view::cut_land_columns(art, 0, 8).has_value());
    CHECK_FALSE(wh::renderer::match_view::cut_land_columns(art, 70, 90).has_value());
    art.clip_top = art.height;
    CHECK_FALSE(wh::renderer::match_view::cut_land_columns(art, 0, 30).has_value());
}

TEST_CASE("a picture lands framed by its recoloured twin when there is one", "[world][land]") {
    IndexedSurface art(8, 8);
    IndexedSurface layer_art(8, 8);
    wh::renderer::match_view::BitPicture collision(8, 8);
    wh::renderer::match_view::BitPicture display(8, 8);
    wh::renderer::match_view::LandArt land{.art = &art,
                                           .collision = collision.plane(),
                                           .display = display.plane(),
                                           .layer_art = &layer_art,
                                           .width = 8,
                                           .height = 8};
    const std::vector<std::uint8_t> small{4};
    const std::vector<std::uint8_t> large(16, 6);
    const wh::renderer::ImageView picture{.width = 1, .height = 1, .stride = 1, .pixels = small};
    const wh::renderer::ImageView twin{.width = 4, .height = 4, .stride = 4, .pixels = large};
    CHECK(wh::renderer::match_view::land_image(land, picture, twin, 4, 4).value() ==
          LandRect{.left = 2, .top = 2, .right = 6, .bottom = 6});
    CHECK(art.view().at(4, 4) == 4);
    CHECK(layer_art.view().at(2, 2) == 6);
    CHECK(collision.mask().at(4, 4));
    CHECK_FALSE(collision.mask().at(2, 2));
    // A twin whose rows run past its bytes is refused.
    const wh::renderer::ImageView short_twin{.width = 4, .height = 8, .stride = 4, .pixels = large};
    CHECK(wh::renderer::match_view::land_image(land, picture, short_twin, 4, 4).error() ==
          wh::renderer::BlitFault::SOURCE_OUTSIDE);
    // Without a recoloured art the twin only frames the rectangle.
    land.layer_art = nullptr;
    CHECK(wh::renderer::match_view::land_image(land, picture, twin, 1, 1).value().left == -1);
}

TEST_CASE("the map's border paints its strips in stripes and moves the clip inside them", "[world][land]") {
    Land land;
    IndexedSurface layer(64, 48);
    LandArt art = land.view();
    art.layer_art = &layer;
    // A collision mask smaller than the art keeps to itself.
    BitPicture small(60, 44);
    art.collision = small.plane();
    const wh::renderer::match_view::BorderColours colours{.art = {20, 21}, .layer = {30, 31}};
    CHECK(wh::renderer::match_view::draw_map_border(art, {.left = true, .right = true, .top = true, .bottom = true},
                                                    colours) ==
          LandRect{.left = 0, .top = 0, .right = 64, .bottom = 48});
    CHECK(art.clip_left == 8);
    CHECK(art.clip_top == 8);
    CHECK(art.width == 56);
    CHECK(art.height == 40);
    // (x - y + 4) >> 3, lowest bit: x 0..3 on row 0 the first colour, from 4
    // the second; a row lower moves it a pixel right.
    CHECK(land.art.at(3, 0) == 20);
    CHECK(land.art.at(4, 0) == 21);
    CHECK(land.art.at(4, 1) == 20);
    CHECK(layer.at(4, 0) == 31);
    CHECK(land.art.at(63, 26) == 21);  // (63 - 26 + 4) >> 3 = 5
    CHECK(land.art.at(8, 8) == 9);
    CHECK(small.mask().at(0, 30));
    CHECK(small.mask().at(30, 43));
    CHECK_FALSE(small.mask().at(30, 30));
    // The top alone leaves the other sides.
    Land plain;
    LandArt top = plain.view();
    static_cast<void>(wh::renderer::match_view::draw_map_border(top, {.top = true}, colours));
    CHECK(top.clip_left == 0);
    CHECK(top.width == 64);
    CHECK(plain.art.at(0, 20) == 9);
    CHECK(plain.art.at(0, 7) == 21);  // (0 - 7 + 4) >> 3 = -1
    CHECK(plain.collision.mask().at(0, 7));
}

TEST_CASE("a border on a land narrower than its strips keeps to the land", "[world][land]") {
    IndexedSurface tiny(4, 4);
    BitPicture bits(4, 4);
    LandArt art{.art = &tiny, .collision = bits.plane(), .width = 4, .height = 4};
    const auto drawn = wh::renderer::match_view::draw_map_border(
        art, {.left = true, .right = true, .top = true, .bottom = true}, {.art = {20, 21}, .layer = {}});
    CHECK(drawn == LandRect{.left = 0, .top = 0, .right = 4, .bottom = 4});
    CHECK(art.width == -4);
    CHECK(tiny.at(3, 3) == 20);
    CHECK(bits.mask().at(3, 3));
    // The bottom alone leaves the top's clip.
    LandArt low{.art = &tiny, .collision = bits.plane(), .width = 4, .height = 4};
    static_cast<void>(wh::renderer::match_view::draw_map_border(low, {.bottom = true}, {.art = {22, 23}, .layer = {}}));
    CHECK(low.clip_top == 0);
    CHECK(low.height == -4);
    CHECK(tiny.at(0, 0) == 22);
}
