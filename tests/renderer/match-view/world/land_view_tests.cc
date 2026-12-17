// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::LandView: the land's art kept by the view, carved
// by the match's craters and flooded by its water.
#include <wh/renderer/match_view/world/land_view.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <vector>

using wh::math::Fixed;
using wh::renderer::match_view::LandRect;
using wh::renderer::match_view::LandView;

namespace {

constexpr std::uint16_t SIDE = 32;
constexpr std::uint8_t GROUND = 3;
constexpr std::uint8_t SOIL = 5;
constexpr std::uint8_t RIM = 7;

wh::assets::Image eight_bit(std::uint16_t width, std::uint16_t height, std::uint8_t colour) {
    wh::assets::Image made;
    made.bits_per_pixel = 8;
    made.width = width;
    made.height = height;
    made.stride = width;
    made.pixels.assign((static_cast<std::size_t>(width) * height) + wh::assets::IMAGE_SLACK, colour);
    return made;
}

wh::assets::Image one_bit(std::uint16_t width, std::uint16_t height) {
    wh::assets::Image made;
    made.bits_per_pixel = 1;
    made.width = width;
    made.height = height;
    made.stride = 4;
    made.pixels.assign((made.stride * height) + wh::assets::IMAGE_SLACK, 0xFF);
    return made;
}

wh::renderer::LandArt land(bool masks = true) {
    wh::renderer::LandArt art;
    art.land.art = eight_bit(SIDE, SIDE, GROUND);

    if (masks) {
        art.land.collision = one_bit(SIDE, SIDE);
        art.land.mask = one_bit(SIDE, SIDE);
    }

    art.tile = eight_bit(256, 256, SOIL);
    art.fill_index = RIM;
    return art;
}

// A match whose edits may reach the whole land, as its setup leaves it.
std::unique_ptr<wh::sim::MatchState> whole_land() {
    auto match = std::make_unique<wh::sim::MatchState>();
    match->landscape.clip_right = SIDE;
    match->landscape.clip_bottom = SIDE;
    return match;
}

wh::sim::MatchEvent crater(std::int32_t radius) {
    return wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(16), .y = Fixed::from_int(16)},
                                     .crater_radius = radius};
}

}  // namespace

TEST_CASE("the view starts from land.dat's art and restores all of it", "[land-view]") {
    const auto match = whole_land();
    LandView view(land(), *match);
    CHECK(view.art().width == SIDE);
    CHECK(view.art().at(31, 31) == GROUND);
    CHECK(view.collision().at(5, 5));
    CHECK(view.display().at(5, 5));
    CHECK(view.take_changes() == std::vector<LandRect>{{.left = 0, .top = 0, .right = SIDE, .bottom = SIDE}});
    CHECK(view.take_changes().empty());
    // Without the 1-bit layers the masks are clear.
    const LandView bare(land(false), *match);
    CHECK_FALSE(bare.collision().at(5, 5));
}

TEST_CASE("an explosion's crater shows the soil inside and the rim around it", "[land-view]") {
    auto match = whole_land();
    match->settings.logic_version = 500;
    LandView view(land(), *match);
    static_cast<void>(view.take_changes());
    view.on_event(wh::sim::WaterRise{});
    CHECK(view.take_changes().empty());
    view.on_event(crater(10));
    const auto changes = view.take_changes();
    REQUIRE(changes.size() == 1);
    CHECK(view.art().at(16, 16) == SOIL);
    CHECK_FALSE(view.collision().at(16, 16));
    CHECK(view.art().at(16, 30) == RIM);
    CHECK(view.art().at(0, 0) == GROUND);
    // An indestructible landscape is left whole.
    match->landscape.indestructible = true;
    LandView frozen(land(), *match);
    static_cast<void>(frozen.take_changes());
    frozen.on_event(crater(10));
    CHECK(frozen.take_changes().empty());
    CHECK(frozen.art().at(16, 16) == GROUND);
}

TEST_CASE("each row the water rises over floods", "[land-view]") {
    auto match = whole_land();
    match->data.frame.water_level = 30;
    LandView view(land(), *match);
    static_cast<void>(view.take_changes());
    match->data.frame.water_level = 28;
    view.after_step(*match);
    CHECK(view.take_changes() == std::vector<LandRect>{{.left = 0, .top = 29, .right = SIDE, .bottom = 30},
                                                       {.left = 0, .top = 28, .right = SIDE, .bottom = 29}});
    CHECK(view.art().at(4, 29) == 0);
    CHECK(view.art().at(4, 28) == 0);
    CHECK(view.art().at(4, 27) == GROUND);
    CHECK_FALSE(view.collision().at(4, 28));
    // The water going down floods nothing.
    match->data.frame.water_level = 31;
    view.after_step(*match);
    CHECK(view.take_changes().empty());
    match->data.frame.water_level = 30;
    view.after_step(*match);
    CHECK(view.take_changes().size() == 1);
}

TEST_CASE("the zone closing cuts away the clip outside it, frozen land too", "[land-view]") {
    auto match = whole_land();
    match->landscape.clip_left = 2;
    match->landscape.clip_top = 1;
    match->landscape.clip_right = 30;
    match->landscape.clip_bottom = 31;
    match->landscape.indestructible = true;
    LandView view(land(), *match);
    static_cast<void>(view.take_changes());
    view.on_event(wh::sim::ZoneCut{.left = 10, .right = 20});
    CHECK(view.take_changes() == std::vector<LandRect>{{.left = 2, .top = 1, .right = 10, .bottom = 31},
                                                       {.left = 20, .top = 1, .right = 30, .bottom = 31}});

    for (const std::int32_t x : {2, 9, 20, 29}) {
        CHECK(view.art().at(x, 16) == 0);
        CHECK_FALSE(view.collision().at(x, 16));
        CHECK_FALSE(view.display().at(x, 16));
    }

    // Inside the zone, and outside the clip, the land stays.
    for (const auto& [x, y] : {std::pair{10, 16}, std::pair{19, 16}, std::pair{1, 16}, std::pair{30, 16},
                               std::pair{5, 0}, std::pair{5, 31}}) {
        CHECK(view.art().at(x, y) == GROUND);
        CHECK(view.collision().at(x, y));
    }

    // A zone as wide as the clip cuts nothing.
    view.on_event(wh::sim::ZoneCut{.left = 2, .right = 30});
    CHECK(view.take_changes().empty());
}

TEST_CASE("a cut shape carves with its rim; a landed picture becomes land", "[land-view]") {
    auto match = whole_land();
    // Cut 2: a 1-pixel hole with the 5-pixel border around it, hotspot on it.
    wh::sim::CollisionShape hole{};
    hole.hot_x = 5;
    hole.hot_y = 5;
    hole.mask = {.width = 11, .height = 11, .stride = 4, .rows = std::vector<std::uint8_t>(44, 0)};
    hole.mask.rows[(5 * 4) + 0] = 0x20;  // pixel (5, 5)
    match->setup.landscape_cuts[2] = hole;
    LandView view(land(), *match);
    static_cast<void>(view.take_changes());
    // The match's LandCut, as it cuts: a negative type cuts nothing.
    view.on_event(wh::sim::LandCut{.type = -1, .x = 16, .y = 16});
    CHECK(view.take_changes().empty());
    view.on_event(wh::sim::LandCut{.type = 2, .x = 16, .y = 16});
    CHECK_FALSE(view.collision().at(16, 16));
    CHECK(view.art().at(16, 16) == SOIL);
    CHECK(view.art().at(18, 16) == RIM);  // the grown mask's rim on the land left
    CHECK(view.take_changes() == std::vector<LandRect>{{.left = 11, .top = 11, .right = 22, .bottom = 22}});
    // A type the game data did not give, or past the types, cuts nothing.
    view.cut(3, 16, 16);
    view.cut(99, 16, 16);
    CHECK(view.take_changes().empty());
    // A 3 by 2 picture with a hole in it lands centred; the hole keeps the
    // art under it, and the rest past the art is clipped.
    const std::vector<std::uint8_t> pixels{9, 0, 9, 9, 9, 9};
    const wh::renderer::ImageView girder{.width = 3, .height = 2, .stride = 3, .pixels = pixels};
    REQUIRE(view.land(girder, 16, 16).has_value());
    CHECK(view.art().at(15, 15) == 9);
    CHECK(view.art().at(16, 15) == RIM);  // the picture's 0 leaves the rim under it
    CHECK(view.art().at(16, 16) == 9);
    CHECK(view.collision().at(16, 16));  // the cut's hole is land again
    CHECK(view.take_changes() == std::vector<LandRect>{{.left = 15, .top = 15, .right = 18, .bottom = 17}});
    REQUIRE(view.land(girder, 0, 0).has_value());
    REQUIRE(view.land(girder, 31, 31).has_value());
    REQUIRE(view.land(girder, 16, 32).has_value());
    // A picture whose rows run past its bytes changes nothing.
    static_cast<void>(view.take_changes());
    const wh::renderer::ImageView short_rows{.width = 3, .height = 4, .stride = 3, .pixels = pixels};
    CHECK(view.land(short_rows, 8, 8).error() == wh::renderer::BlitFault::SOURCE_OUTSIDE);
    CHECK(view.take_changes().empty());
    CHECK(view.art().at(0, 0) == 9);
    CHECK(view.art().at(31, 31) == 9);
}

TEST_CASE("the instant replay puts back the land its snapshot kept", "[land-view]") {
    auto match = whole_land();
    match->settings.logic_version = 500;
    match->data.frame.water_level = 30;
    LandView view(land(), *match);
    static_cast<void>(view.take_changes());
    const wh::renderer::match_view::LandSnapshot kept = view.keep();
    view.on_event(crater(10));
    match->data.frame.water_level = 29;
    view.after_step(*match);
    REQUIRE(view.art().at(16, 16) == SOIL);
    REQUIRE(view.art().at(4, 29) == 0);
    REQUIRE(view.keep() != kept);
    static_cast<void>(view.take_changes());
    view.put_back(kept);
    CHECK(view.keep() == kept);
    CHECK(view.art().at(16, 16) == GROUND);
    CHECK(view.art().at(4, 29) == GROUND);
    CHECK(view.collision().at(16, 16));
    CHECK(view.take_changes() == std::vector<LandRect>{{.left = 0, .top = 0, .right = SIDE, .bottom = SIDE}});
    // The water floods again from the level kept.
    view.after_step(*match);
    CHECK(view.take_changes().size() == 1);
}

TEST_CASE("a map's border is painted in its stripes, all round or along the top", "[land-view]") {
    auto art = land();
    art.border_colours = {40, 41};
    // land.dat's border alone: the top strip.
    auto match = whole_land();
    match->setup.has_border = true;
    match->landscape.clip_top = 8;
    LandView top(art, *match);
    // Row 0: colour ((x + 4) >> 3) & 1, so 40 to x 3, then 41.
    CHECK(top.art().at(0, 0) == 40);
    CHECK(top.art().at(3, 0) == 40);
    CHECK(top.art().at(4, 0) == 41);
    // Row 7 moves 7 to the right.
    CHECK(top.art().at(10, 7) == 40);
    CHECK(top.art().at(11, 7) == 41);
    CHECK(top.art().at(0, 8) == GROUND);
    CHECK(top.art().at(0, 31) == GROUND);
    CHECK(top.art().at(31, 20) == GROUND);
    // An explosion keeps below the strip.
    static_cast<void>(top.take_changes());
    top.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(16), .y = Fixed::from_int(4)}, .crater_radius = 10});
    CHECK(top.art().at(16, 4) == 40);
    CHECK(top.art().at(16, 10) == SOIL);
    // The scheme's indestructible border: every edge, the clip inside it.
    match->settings.roof_without_border = true;
    match->landscape.clip_left = 8;
    match->landscape.clip_right = SIDE - 8;
    match->landscape.clip_bottom = SIDE - 8;
    LandView all(art, *match);
    CHECK(all.art().at(0, 20) == 40);   // (0 - 20 + 4) >> 3 = -2
    CHECK(all.art().at(0, 24) == 41);   // (0 - 24 + 4) >> 3 = -3
    CHECK(all.art().at(31, 20) == 41);  // (31 - 20 + 4) >> 3 = 1
    CHECK(all.art().at(20, 31) == 41);  // (20 - 31 + 4) >> 3 = -1
    CHECK(all.art().at(16, 16) == GROUND);
    static_cast<void>(all.take_changes());
    all.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(26), .y = Fixed::from_int(26)}, .crater_radius = 10});
    CHECK(all.art().at(28, 28) == 40);
    CHECK(all.art().at(21, 21) == SOIL);
    // No border: the art as land.dat has it.
    match->settings.roof_without_border = false;
    match->setup.has_border = false;
    const LandView none(art, *match);
    CHECK(none.art().at(0, 0) == GROUND);
}
