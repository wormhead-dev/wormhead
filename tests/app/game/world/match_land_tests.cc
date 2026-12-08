// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/match_resources.hh>
#include <world/match_land.hh>

#include <wh/assets/text/language.hh>
#include <wh/math/fixed.hh>
#include <wh/renderer/driver/display_driver.hh>
#include <wh/renderer/gpu/recorder.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/sim/events/explosion_effects.hh>
#include <wh/sim/events/land_edit.hh>

#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

using wh::assets::BASE_LANGUAGE;
using wh::game::MatchLand;
using wh::game::MatchResources;
using wh::math::Fixed;
using wh::renderer::ImageView;
using wh::sim::LandImaged;
using wh::sim::LandImageKind;

namespace {

constexpr std::int32_t WIDTH = 640;
constexpr std::int32_t HEIGHT = 480;
constexpr std::int32_t EMPTY = 0;

// The synthetic match's land on a display driver.
struct Land {
    wh::testing::SyntheticMatch match;
    std::unique_ptr<MatchResources> resources =
        MatchResources::load(match.folder(), BASE_LANGUAGE, std::vector(match.land_dat), match.built->settings, WIDTH)
            .value();
    wh::renderer::gpu::Recorder recorder{WIDTH, HEIGHT};
    wh::renderer::DisplayDriver driver{recorder, *resources->art().sprites, *resources};
    MatchLand land{resources->art(), match.built->state, driver};

    [[nodiscard]] std::int32_t at(std::int32_t x, std::int32_t y) const { return land.view().art().at(x, y).value(); }

    // The top of the first `rows` pixels down the land's middle column that
    // all are, or all aren't, land.
    [[nodiscard]] std::int32_t run_top(bool solid, std::int32_t rows) const {
        const ImageView art = land.view().art();
        std::int32_t run = 0;
        for (std::int32_t y = 0; y < art.height; ++y) {
            run = (at(art.width / 2, y) != EMPTY) == solid ? run + 1 : 0;
            if (run == rows) {
                return y + 1 - rows;
            }
        }

        FAIL("the land's middle column has no such run");
        return 0;
    }
};

}  // namespace

TEST_CASE("an explosion carves the match's land", "[game]") {
    constexpr std::int32_t DEPTH = 20;
    constexpr std::int32_t RADIUS = 30;

    Land land;
    const std::int32_t x = land.land.view().art().width / 2;
    // Under the surface, with land below the crater too.
    const std::int32_t y = land.run_top(true, DEPTH + (3 * RADIUS)) + DEPTH;
    REQUIRE(land.at(x, y) != EMPTY);

    land.land.on_event(wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(x), .y = Fixed::from_int(y)},
                                                 .crater_radius = RADIUS});
    CHECK(land.at(x, y) == EMPTY);
    CHECK(land.at(x, y + (2 * RADIUS)) != EMPTY);
}

TEST_CASE("a girder and an arrow land on the match's land as their pictures", "[game]") {
    constexpr std::int32_t APART = 40;
    constexpr std::int32_t ROOM = 40;

    Land land;
    const std::int32_t x = land.land.view().art().width / 2;
    const std::int32_t y = land.run_top(false, ROOM) + (ROOM / 2);
    REQUIRE(land.at(x, y) == EMPTY);
    REQUIRE(land.at(x + APART, y) == EMPTY);

    // The first short girder is the target pictures' second, after the stop sign.
    land.land.on_event(LandImaged{.kind = LandImageKind::GIRDER, .index = 1, .x = x, .y = y});
    CHECK(land.at(x, y) != EMPTY);
    land.land.on_event(LandImaged{.kind = LandImageKind::ARROW, .index = 5, .x = x + APART, .y = y});
    CHECK(land.at(x + APART, y) != EMPTY);
}

TEST_CASE("a picture the art doesn't have lands nothing", "[game]") {
    constexpr std::int32_t PAST_THE_TARGETS = 19;
    constexpr std::int32_t PAST_THE_ARROWS = 32;
    constexpr std::int32_t ROOM = 40;

    Land land;
    const std::int32_t x = land.land.view().art().width / 2;
    const std::int32_t y = land.run_top(false, ROOM) + (ROOM / 2);

    land.land.on_event(LandImaged{.kind = LandImageKind::GIRDER, .index = PAST_THE_TARGETS, .x = x, .y = y});
    land.land.on_event(LandImaged{.kind = LandImageKind::ARROW, .index = PAST_THE_ARROWS, .x = x, .y = y});
    land.land.on_event(LandImaged{.kind = LandImageKind::GIRDER, .index = -1, .x = x, .y = y});
    CHECK(land.at(x, y) == EMPTY);
}
