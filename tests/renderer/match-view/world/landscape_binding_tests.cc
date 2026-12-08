// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's landscape binding: what the landscape's drawing,
// tick, setup and debris push read from a wh-sim match.
#include <wh/renderer/match_view/world/landscape_binding.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>

using wh::math::Fixed;
using wh::renderer::match_view::LandscapeLook;

namespace {

namespace sim = wh::sim;

// A match whose manager owns a landscape entity, with the fields the
// binding reads set apart from each other.
struct Fixture {
    std::unique_ptr<sim::MatchState> match = std::make_unique<sim::MatchState>();
    sim::ObjectId landscape_id{};

    Fixture() {
        const sim::ObjectId root = match->objects.add_root(sim::Manager{});
        sim::LandscapeEntity landscape{};
        landscape.entity.block.x = Fixed::from_int(12);
        landscape.entity.block.y = Fixed::from_int(-34);
        landscape.block.map_width = 1920;
        landscape.block.wind = Fixed::from_raw(-0x1234);
        landscape_id = match->objects.add(root, landscape);
        match->setup.has_display = true;
        match->setup.has_border = true;
        match->setup.map_left = Fixed::from_int(-64);
        match->setup.map_right = Fixed::from_int(1984);
        match->setup.map_top = Fixed::from_int(-500);
        match->setup.map_height = 696;
        match->data.frame.water_level = 600;
        match->data.frame.lowest_spawn_y = 800;
        match->transient.sync.replaying = 1;
        match->settings.logic_version = 400;
    }

    [[nodiscard]] const sim::LandscapeEntity& landscape() const {
        return match->objects.get<sim::LandscapeEntity>(landscape_id);
    }
};

LandscapeLook look() {
    return {.detail = 4,
            .sky_gradient = wh::renderer::ImageId{9},
            .backdrop_colour = 3,
            .water_colour = 5,
            .sky_in_bands = true,
            .sky_fixed = false,
            .transparent_capture = true,
            .debris_parallax = Fixed::from_int(20)};
}

}  // namespace

TEST_CASE("the landscape entity is found in the match's tree, unless it was removed", "[landscape-binding]") {
    const Fixture fixture;
    CHECK(wh::renderer::match_view::find_landscape(*fixture.match) == &fixture.landscape());
    fixture.match->objects.remove(fixture.landscape_id);
    CHECK(wh::renderer::match_view::find_landscape(*fixture.match) == nullptr);
    CHECK(wh::renderer::match_view::find_landscape(sim::MatchState{}) == nullptr);
}

TEST_CASE("the camera's floor sits 160 px below the water, at least 768 under the map's top", "[landscape-binding]") {
    const Fixture fixture;
    CHECK(wh::renderer::match_view::camera_floor(*fixture.match) == Fixed::from_int(760));
    fixture.match->data.frame.water_level = 0;  // 160 is above -500 + 768
    CHECK(wh::renderer::match_view::camera_floor(*fixture.match) == Fixed::from_int(268));

    // Its whole part plus 40 reaching 0x8000 pins it from logic version 287.
    fixture.match->data.frame.water_level = 0x7FD8 - 160;
    CHECK(wh::renderer::match_view::camera_floor(*fixture.match) == Fixed::from_raw(0x7FD70000));
    fixture.match->settings.logic_version = 286;
    CHECK(wh::renderer::match_view::camera_floor(*fixture.match) == Fixed::from_int(0x7FD8));
    fixture.match->settings.logic_version = 400;
    fixture.match->data.frame.water_level = 0x7FD6 - 160;
    CHECK(wh::renderer::match_view::camera_floor(*fixture.match) == Fixed::from_int(0x7FD6));
}

TEST_CASE("the setup reads the display, the border, the map's sides and the water", "[landscape-binding]") {
    const Fixture fixture;
    const std::array<std::uint8_t, 3> column{1, 2, 3};
    const auto setup = wh::renderer::match_view::landscape_view_setup(*fixture.match, column);
    CHECK(setup.has_display);
    CHECK(setup.has_border);
    CHECK(setup.map_left == Fixed::from_int(-64));
    CHECK(setup.map_right == Fixed::from_int(1984));
    CHECK(setup.water_line == 600);
    CHECK(setup.sky_gradient_column.data() == column.data());
}

TEST_CASE("the tick reads the entity's wind and width, the replay, the water and the bubbles' line",
          "[landscape-binding]") {
    const Fixture fixture;
    const auto tick = wh::renderer::match_view::landscape_tick(*fixture.match, fixture.landscape(), look());
    CHECK(tick.wind == Fixed::from_raw(-0x1234));
    CHECK(tick.map_width == 1920);
    CHECK(tick.replaying);
    CHECK(tick.detail == 4);
    CHECK(tick.water_line == 600);
    CHECK(tick.bubble_line == 800);
    CHECK(tick.map_left == Fixed::from_int(-64));
    CHECK(tick.map_right == Fixed::from_int(1984));
    fixture.match->transient.sync.replaying = 0;
    CHECK_FALSE(wh::renderer::match_view::landscape_tick(*fixture.match, fixture.landscape(), look()).replaying);
}

TEST_CASE("the scene reads the entity, the view, the match and the look", "[landscape-binding]") {
    const Fixture fixture;
    wh::renderer::match_view::LandscapeView view;
    view.wave_phase = 0x1234;
    view.sky_bands[1] = 77;
    view.sky_band_count = 2;
    const auto scene =
        wh::renderer::match_view::landscape_scene(*fixture.match, fixture.landscape(), view, look(), 0x8000);
    CHECK(scene.land_x == Fixed::from_int(12));
    CHECK(scene.land_y == Fixed::from_int(-34));
    CHECK(scene.map_width == 1920);
    CHECK(scene.wave_phase == 0x1234);
    CHECK(scene.sky_bands[1] == 77);
    CHECK(scene.sky_band_count == 2);
    CHECK(scene.water_line == 600);
    CHECK(scene.between_steps == 0x8000);
    CHECK(scene.detail == 4);
    CHECK(scene.sky_gradient == wh::renderer::ImageId{9});
    CHECK(scene.map_top == Fixed::from_int(-500));
    CHECK(scene.map_bottom == Fixed::from_int(760));
    CHECK(scene.map_height == 696);
    CHECK(scene.backdrop_colour == 3);
    CHECK(scene.water_colour == 5);
    CHECK(scene.sky_in_bands);
    CHECK_FALSE(scene.sky_fixed);
    CHECK(scene.transparent_capture);
}

TEST_CASE("an explosion pushes the debris by its strength from its centre", "[landscape-binding]") {
    const Fixture fixture;
    sim::ExplosionEffects effects;
    effects.blast.x = Fixed::from_int(100);
    effects.blast.y = Fixed::from_int(200);
    effects.blast.strength = 30;
    const wh::renderer::Camera camera{.x = Fixed::from_int(1), .y = Fixed::from_int(2), .anchor_x = {}, .anchor_y = {}};
    const auto blast = wh::renderer::match_view::debris_blast(*fixture.match, effects, look(), camera);
    CHECK(blast.radius == 30);
    CHECK(blast.x == Fixed::from_int(100));
    CHECK(blast.y == Fixed::from_int(200));
    CHECK(blast.parallax_depth == Fixed::from_int(20));
    CHECK(blast.camera.y == Fixed::from_int(2));
    CHECK(blast.logic_version == 400);
}
