// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::LandscapeView: the landscape entity's drawing state
// set up, moved on between steps, and its debris pushed by explosions.
#include <wh/math/distance.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/world/landscape_view.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <vector>

using wh::math::Fixed;
using wh::renderer::match_view::BubbleSpawn;
using wh::renderer::match_view::DebrisBlast;
using wh::renderer::match_view::DebrisParticle;
using wh::renderer::match_view::LandscapeTick;
using wh::renderer::match_view::LandscapeView;
using wh::renderer::match_view::LandscapeViewError;
using wh::renderer::match_view::LandscapeViewSetup;

namespace {

constexpr std::uint32_t SEED = 0x87654321;
// The generator after one draw, two, and two for each of 200 and 66
// particles.
constexpr std::uint32_t SEED_AFTER_TWO = 0xB38155FB;
constexpr std::uint32_t SEED_AFTER_200 = 0x8B548131;
constexpr std::uint32_t SEED_AFTER_66 = 0xD7B41C65;
constexpr std::int32_t MOST_NEGATIVE = std::numeric_limits<std::int32_t>::min();
constexpr std::int32_t MOST_POSITIVE = std::numeric_limits<std::int32_t>::max();

LandscapeViewSetup displayed() {
    return {.has_display = true,
            .has_border = false,
            .map_left = Fixed::from_int(-100),
            .map_right = Fixed::from_int(1900),
            .water_line = 1000,
            .sky_gradient_column = {}};
}

LandscapeTick quiet_tick() {
    return {.wind = Fixed(),
            .map_width = 1000,
            .replaying = false,
            .detail = 0,
            .water_line = 500,
            .bubble_line = 600,
            .map_left = Fixed::from_int(-100),
            .map_right = Fixed::from_int(1900)};
}

// A view one tick past a bubble, with the given particles.
LandscapeView with_debris(const std::vector<DebrisParticle>& particles) {
    LandscapeView view;
    view.random = SEED;
    view.steps = 1;
    view.debris_count = static_cast<std::int32_t>(particles.size());

    for (std::size_t index = 0; index < particles.size(); ++index) {
        view.debris.at(index) = particles[index];
    }

    return view;
}

DebrisParticle resting_at(std::int32_t x, std::int32_t y) {
    return {.x = Fixed::from_raw(x),
            .y = Fixed::from_raw(y),
            .x_velocity = Fixed(),
            .y_velocity = Fixed(),
            .parallax_scale = Fixed::from_int(1),
            .phase = 0,
            .fall_rate = 262};
}

}  // namespace

TEST_CASE("a landscape without a display has no sky bands and no debris", "[landscape-view]") {
    const auto view = wh::renderer::match_view::start_landscape_view({.has_display = false,
                                                                      .has_border = false,
                                                                      .map_left = Fixed(),
                                                                      .map_right = Fixed(),
                                                                      .water_line = -256,
                                                                      .sky_gradient_column = {}});
    REQUIRE(view.has_value());
    CHECK(view->random == SEED);
    CHECK(view->debris_count == 0);
    CHECK(view->sky_band_count == 0);
    CHECK(view->live_debris().empty());
}

TEST_CASE("the sky's bands are the gradient's first twenty distinct colours, top first", "[landscape-view]") {
    std::vector<std::uint8_t> column{3, 3, 5, 3};

    for (std::uint8_t colour = 10; colour < 40; ++colour) {
        column.push_back(colour);
    }

    LandscapeViewSetup setup = displayed();
    setup.sky_gradient_column = column;
    const auto view = wh::renderer::match_view::start_landscape_view(setup);
    REQUIRE(view.has_value());
    REQUIRE(view->sky_band_count == 20);
    CHECK(view->sky_bands[0] == 3);
    CHECK(view->sky_bands[1] == 5);
    CHECK(view->sky_bands[2] == 10);
    CHECK(view->sky_bands[19] == 27);
}

TEST_CASE("the debris starts spread across the map at drawn heights and fall rates", "[landscape-view]") {
    const auto view = wh::renderer::match_view::start_landscape_view(displayed());
    REQUIRE(view.has_value());
    REQUIRE(view->live_debris().size() == 200);
    CHECK(view->random == SEED_AFTER_200);
    // x = left + 2000 * index / 200; y = (seed & 0xFFF) % 1256 - 256 for the
    // first; the layers a third, two thirds and the whole step.
    CHECK(view->debris[0] == DebrisParticle{.x = Fixed::from_int(-100),
                                            .y = Fixed::from_int(545),
                                            .x_velocity = Fixed(),
                                            .y_velocity = Fixed(),
                                            .parallax_scale = Fixed::from_raw(0x5555),
                                            .phase = 0,
                                            .fall_rate = 428});
    CHECK(view->debris[1] == DebrisParticle{.x = Fixed::from_int(-90),
                                            .y = Fixed::from_int(19),
                                            .x_velocity = Fixed(),
                                            .y_velocity = Fixed(),
                                            .parallax_scale = Fixed::from_raw(0xAAAA),
                                            .phase = 0,
                                            .fall_rate = 368});
    CHECK(view->debris[2].parallax_scale == Fixed::from_int(1));
    CHECK(view->debris[2].fall_rate == 528);

    LandscapeViewSetup bordered = displayed();
    bordered.has_border = true;
    const auto fewer = wh::renderer::match_view::start_landscape_view(bordered);
    REQUIRE(fewer.has_value());
    CHECK(fewer->live_debris().size() == 66);
    CHECK(fewer->random == SEED_AFTER_66);
}

TEST_CASE("a water line of -256 faults the debris' heights", "[landscape-view]") {
    LandscapeViewSetup setup = displayed();
    setup.water_line = -256;
    CHECK(wh::renderer::match_view::start_landscape_view(setup).error() == LandscapeViewError::WATER_LINE_DIVIDE_FAULT);
}

TEST_CASE("the wind bar slides in a tenth of the way at least 0x7AE a tick, and away in a replay", "[landscape-view]") {
    LandscapeView view;
    view.steps = 1;
    REQUIRE(wh::renderer::match_view::tick_landscape_view(view, quiet_tick()).has_value());
    CHECK(view.wind_bar_target == Fixed::from_int(1));
    CHECK(view.wind_bar_slide == Fixed::from_raw(6553));

    LandscapeTick replay = quiet_tick();
    replay.replaying = true;
    view.wind_bar_slide = Fixed::from_raw(0x800);
    REQUIRE(wh::renderer::match_view::tick_landscape_view(view, replay).has_value());
    CHECK(view.wind_bar_target == Fixed());
    CHECK(view.wind_bar_slide == Fixed::from_raw(0x52));
    REQUIRE(wh::renderer::match_view::tick_landscape_view(view, replay).has_value());
    CHECK(view.wind_bar_slide == Fixed());
}

TEST_CASE("the waves keep to a word and the arrows move with the wind's strength", "[landscape-view]") {
    LandscapeView view;
    view.steps = 1;
    view.wave_phase = 0xFFF0;
    LandscapeTick tick = quiet_tick();
    tick.wind = Fixed::from_int(-3);
    REQUIRE(wh::renderer::match_view::tick_landscape_view(view, tick).has_value());
    CHECK(view.wave_phase == 0x79E);
    CHECK(view.arrow_phase == 0x1051E);
    CHECK(view.steps == 2);

    view.arrow_phase = 0;
    tick.wind = Fixed::from_raw(MOST_NEGATIVE);  // abs() keeps it negative
    REQUIRE(wh::renderer::match_view::tick_landscape_view(view, tick).has_value());
    CHECK(view.arrow_phase == (MOST_NEGATIVE / 3) + 0x51E);
}

TEST_CASE("a bubble rises from a random column every eighth tick", "[landscape-view]") {
    for (const std::int32_t steps : {0, 8, -8}) {
        LandscapeView view;
        view.random = SEED;
        view.steps = steps;
        const auto spawn = wh::renderer::match_view::tick_landscape_view(view, quiet_tick());
        REQUIRE(spawn.has_value());
        // 0x4321 % 1512 = 553, 256 to the left; size (draw >> 16) % 3 + 1.
        CHECK(*spawn == BubbleSpawn{.x = Fixed::from_int(297), .y = Fixed::from_int(600), .size = 2});
        CHECK(view.random == SEED_AFTER_TWO);
    }

    LandscapeView view;
    view.random = SEED;
    view.steps = 3;
    const auto none = wh::renderer::match_view::tick_landscape_view(view, quiet_tick());
    REQUIRE(none.has_value());
    CHECK_FALSE(none->has_value());
    CHECK(view.random == SEED);
}

TEST_CASE("a map width of -512 faults the bubble's column", "[landscape-view]") {
    LandscapeView view;
    LandscapeTick tick = quiet_tick();
    tick.map_width = -512;
    CHECK(wh::renderer::match_view::tick_landscape_view(view, tick).error() ==
          LandscapeViewError::MAP_WIDTH_DIVIDE_FAULT);
}

TEST_CASE("the debris moves with the wind and its fall rate from detail 4", "[landscape-view]") {
    const DebrisParticle drifting{.x = Fixed::from_int(5),
                                  .y = Fixed::from_int(10),
                                  .x_velocity = Fixed::from_int(2),
                                  .y_velocity = Fixed::from_int(-1),
                                  .parallax_scale = Fixed::from_raw(0x8000),
                                  .phase = 7,
                                  .fall_rate = 300};
    LandscapeTick tick = quiet_tick();
    tick.wind = Fixed::from_raw(0x1000);
    tick.detail = 3;
    LandscapeView still = with_debris({drifting});
    REQUIRE(wh::renderer::match_view::tick_landscape_view(still, tick).has_value());
    CHECK(still.debris[0] == drifting);
    CHECK(still.random == SEED);

    tick.detail = 4;
    LandscapeView moving = with_debris({drifting});
    REQUIRE(wh::renderer::match_view::tick_landscape_view(moving, tick).has_value());
    CHECK(moving.debris[0] == DebrisParticle{.x = Fixed::from_int(6),
                                             .y = Fixed::from_int(9),
                                             .x_velocity = Fixed::from_raw(125157),
                                             .y_velocity = Fixed::from_raw(-40009),
                                             .parallax_scale = Fixed::from_raw(0x8000),
                                             .phase = 307,
                                             .fall_rate = 300});
    CHECK(moving.random == SEED_AFTER_TWO);
}

TEST_CASE("debris that reaches the water starts again in the sky, and wraps round the map", "[landscape-view]") {
    LandscapeTick tick = quiet_tick();
    tick.detail = 4;
    DebrisParticle sinking = resting_at(Fixed::from_int(-99).raw(), Fixed::from_int(499).raw());
    sinking.x_velocity = Fixed::from_int(-4);
    sinking.y_velocity = Fixed::from_int(2);
    LandscapeView left = with_debris({sinking});
    REQUIRE(wh::renderer::match_view::tick_landscape_view(left, tick).has_value());
    CHECK(left.debris[0].x == Fixed::from_int(1897));
    CHECK(left.debris[0].y == Fixed::from_int(-256));

    DebrisParticle drifting = resting_at(Fixed::from_int(1899).raw(), 0);
    drifting.x_velocity = Fixed::from_int(4);
    LandscapeView right = with_debris({drifting});
    REQUIRE(wh::renderer::match_view::tick_landscape_view(right, tick).has_value());
    CHECK(right.debris[0].x == Fixed::from_int(-97));
    CHECK(right.debris[0].y == Fixed());
}

namespace {

DebrisBlast blast_at(std::int32_t x, std::int32_t y, std::int32_t radius) {
    return {.radius = radius,
            .x = Fixed::from_raw(x),
            .y = Fixed::from_raw(y),
            .parallax_depth = Fixed(),
            .camera = {},
            .logic_version = 400};
}

// The velocity a resting particle at (x, y) takes from a blast whose centre
// on the debris layer is (centre_x, centre_y).
DebrisParticle pushed(std::int32_t x, std::int32_t y, std::int32_t centre_x, std::int32_t centre_y, std::int32_t radius,
                      std::int32_t falloff) {
    Fixed dx = Fixed::from_raw(wh::math::wrapping_sub(x, centre_x));
    Fixed dy = Fixed::from_raw(wh::math::wrapping_sub(y, centre_y));
    static_cast<void>(wh::math::normalize(dx, dy, 400));
    const auto strength = static_cast<std::int32_t>((static_cast<std::int64_t>(falloff) * radius) >> 16);
    DebrisParticle particle = resting_at(x, y);
    particle.x_velocity = Fixed::from_raw(wh::math::wrapping_mul(dx.raw(), strength) / 2);
    particle.y_velocity = Fixed::from_raw(wh::math::wrapping_mul(dy.raw(), strength) / 2);
    return particle;
}

}  // namespace

TEST_CASE("a blast pushes the debris within ten times its radius, harder the nearer", "[landscape-view]") {
    // Reach 10 * 4 = 40 px, measured as |dx| + |dy|: a particle 10 px right
    // and 10 px down gets half the push, one 30 px right a quarter, one 41 px
    // away none.
    LandscapeView view = with_debris({resting_at(Fixed::from_int(110).raw(), Fixed::from_int(60).raw()),
                                      resting_at(Fixed::from_int(130).raw(), Fixed::from_int(50).raw()),
                                      resting_at(Fixed::from_int(141).raw(), Fixed::from_int(50).raw()),
                                      resting_at(Fixed::from_int(100).raw(), Fixed::from_int(50).raw())});
    REQUIRE(
        wh::renderer::match_view::push_debris(view, blast_at(Fixed::from_int(100).raw(), Fixed::from_int(50).raw(), 4))
            .has_value());
    const std::int32_t centre_x = Fixed::from_int(100).raw();
    const std::int32_t centre_y = Fixed::from_int(50).raw();
    CHECK(view.debris[0] ==
          pushed(Fixed::from_int(110).raw(), Fixed::from_int(60).raw(), centre_x, centre_y, 4, 0x8000));
    CHECK(view.debris[1] ==
          pushed(Fixed::from_int(130).raw(), Fixed::from_int(50).raw(), centre_x, centre_y, 4, 0x4000));
    CHECK(view.debris[2] == resting_at(Fixed::from_int(141).raw(), Fixed::from_int(50).raw()));
    CHECK(view.debris[3] == resting_at(centre_x, centre_y));  // at the centre: no direction

    LandscapeView calm = with_debris({resting_at(Fixed::from_int(110).raw(), Fixed::from_int(60).raw())});
    REQUIRE(wh::renderer::match_view::push_debris(calm, blast_at(centre_x, centre_y, 0)).has_value());  // no reach
    CHECK(calm.debris[0] == resting_at(Fixed::from_int(110).raw(), Fixed::from_int(60).raw()));
}

TEST_CASE("a distance past 2^31 pushes with the whole strength", "[landscape-view]") {
    // dx = INT32_MIN: abs() keeps it negative, the distance is taken as 0.
    const std::int32_t x = 0;
    LandscapeView view = with_debris({resting_at(x, 0)});
    DebrisBlast blast = blast_at(MOST_NEGATIVE, 0, 4);
    REQUIRE(wh::renderer::match_view::push_debris(view, blast).has_value());
    // The layer's projection keeps the blast's x (depth 0, camera at 0).
    CHECK(view.debris[0] == pushed(x, 0, MOST_NEGATIVE, 0, 4, 0x10000));
}

TEST_CASE("the blast's x is projected into the debris layer, pinned where it wraps", "[landscape-view]") {
    struct Case {
        std::int32_t x;
        std::int32_t camera_x;
        std::int32_t anchor_x;
        std::int32_t depth;
        std::int32_t centre;
    };

    // Depth 0x1000000 moves the layer at half the camera's rate; the
    // camera's fraction is dropped.
    const std::array cases{
        Case{Fixed::from_int(120).raw(), Fixed::from_int(100).raw() + 0x8000, 0, 0x1000000, Fixed::from_int(70).raw()},
        Case{MOST_NEGATIVE, 0x10000, 0, 0, -0x7FFF0000},                     // the difference pinned low
        Case{0x7FFF0000, -0x10000, 0, 0, 0x7FFEFFFF},                        // ... and high
        Case{-0x50000000, -0x10000, -0x7FFF0000, 0x1000000, MOST_NEGATIVE},  // the sum pinned low
        Case{0x50000000, 0x10000, 0x7FFF0000, 0x1000000, MOST_POSITIVE},     // ... and high
        Case{Fixed::from_int(-1).raw(), 0x10000, 0, 0x1000000, -0x18000},
        Case{Fixed::from_int(5).raw(), Fixed::from_int(-3).raw(), 0, 0x1000000, 0x68000},
        Case{Fixed::from_int(-5).raw(), Fixed::from_int(-1).raw(), 0, 0x1000000, -0x48000},
    };

    for (const Case& test : cases) {
        CAPTURE(test.x, test.camera_x, test.anchor_x, test.depth);
        // A particle at the centre is not pushed; one a step to its left is.
        const std::int32_t beside = wh::math::wrapping_sub(test.centre, 1);
        LandscapeView view = with_debris({resting_at(test.centre, 0), resting_at(beside, 0)});
        DebrisBlast blast = blast_at(test.x, 0, 1000);
        blast.parallax_depth = Fixed::from_raw(test.depth);
        blast.camera = {.x = Fixed::from_raw(test.camera_x),
                        .y = Fixed(),
                        .anchor_x = Fixed::from_raw(test.anchor_x),
                        .anchor_y = Fixed()};
        REQUIRE(wh::renderer::match_view::push_debris(view, blast).has_value());
        CHECK(view.debris[0] == resting_at(test.centre, 0));
        CHECK(view.debris[1].x_velocity < Fixed());
    }
}

TEST_CASE("a layer too far forward keeps the blast's y as its x, and one at 1..512 in front faults",
          "[landscape-view]") {
    const std::int32_t y = Fixed::from_int(40).raw();
    LandscapeView view = with_debris({resting_at(y, y), resting_at(wh::math::wrapping_sub(y, 1), y)});
    DebrisBlast blast = blast_at(Fixed::from_int(500).raw(), y, 1000);
    blast.parallax_depth = Fixed::from_raw(-0x1000000);
    REQUIRE(wh::renderer::match_view::push_debris(view, blast).has_value());
    CHECK(view.debris[0] == resting_at(y, y));
    CHECK(view.debris[1].x_velocity < Fixed());

    blast.parallax_depth = Fixed::from_raw(-0x1000000 + 0x200);
    CHECK(wh::renderer::match_view::push_debris(view, blast).error() == LandscapeViewError::PARALLAX_DIVIDE_FAULT);
}
