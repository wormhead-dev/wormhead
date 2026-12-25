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
using wh::game::test::MatchLandAccess;
using wh::math::Fixed;
using wh::renderer::ImageView;
using wh::sim::LandImaged;
using wh::sim::LandImageKind;

struct wh::game::test::MatchLandAccess {
    [[nodiscard]] static std::size_t tracked_sky_bytes(const wh::game::MatchLand& land) {
        return land.shown_terrain_.size();
    }

    [[nodiscard]] static std::size_t tracked_sky_capacity(const wh::game::MatchLand& land) {
        return land.shown_terrain_.capacity();
    }

    [[nodiscard]] static std::size_t pending_sky_patches(const wh::game::MatchLand& land) {
        return land.sky_pending_.size();
    }
};

namespace {

constexpr std::int32_t WIDTH = 640;
constexpr std::int32_t HEIGHT = 480;
constexpr std::int32_t EMPTY = 0;

// The synthetic match's land on a display driver.
struct Land {
    explicit Land(bool sky_shadows = false, bool sky_shadows_active = true)
        : land{resources->art(), match.built->state, driver, sky_shadows, sky_shadows_active} {}

    wh::testing::SyntheticMatch match;
    std::unique_ptr<MatchResources> resources =
        MatchResources::load(match.folder(), BASE_LANGUAGE, std::vector(match.land_dat), match.built->settings, WIDTH)
            .value();
    wh::renderer::gpu::Recorder recorder{WIDTH, HEIGHT};
    wh::renderer::DisplayDriver driver{recorder, *resources->art().sprites, *resources};
    MatchLand land;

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

TEST_CASE("land keeps no sky terrain snapshot unless sky shadows are on", "[game]") {
    Land plain;
    CHECK(plain.land.terrain().pixels.empty());
    CHECK(plain.land.revision() == 0);
    CHECK(MatchLandAccess::tracked_sky_bytes(plain.land) == 0);
    CHECK(MatchLandAccess::tracked_sky_capacity(plain.land) == 0);
    CHECK(MatchLandAccess::pending_sky_patches(plain.land) == 0);
    const wh::renderer::ImageView art = plain.land.view().art();
    const std::int32_t x = art.width / 2;
    const std::int32_t y = plain.run_top(true, 40) + 10;
    plain.land.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(x), .y = Fixed::from_int(y)}, .crater_radius = 10});
    plain.land.after_step(plain.match.built->state);
    plain.land.show_changes();
    plain.land.begin_frame();
    CHECK(plain.land.terrain().pixels.empty());
    CHECK(plain.land.revision() == 0);
    CHECK(MatchLandAccess::tracked_sky_bytes(plain.land) == 0);
    CHECK(MatchLandAccess::tracked_sky_capacity(plain.land) == 0);
    CHECK(MatchLandAccess::pending_sky_patches(plain.land) == 0);

    Land guarded(true);
    CHECK_FALSE(guarded.land.terrain().pixels.empty());
    CHECK(guarded.land.revision() > 0);
    CHECK(MatchLandAccess::tracked_sky_bytes(guarded.land) ==
          static_cast<std::size_t>(art.width) * static_cast<std::size_t>(art.height));
    CHECK(MatchLandAccess::tracked_sky_capacity(guarded.land) >= MatchLandAccess::tracked_sky_bytes(guarded.land));
    CHECK(MatchLandAccess::pending_sky_patches(guarded.land) == 0);
}

TEST_CASE("land tracks displayed terrain for a requested sky mask while the backend hides it", "[game]") {
    Land hidden(true, false);
    const wh::renderer::ImageView art = hidden.land.view().art();
    const std::size_t map_pixels = static_cast<std::size_t>(art.width) * static_cast<std::size_t>(art.height);
    CHECK(hidden.land.terrain().pixels.empty());
    CHECK(hidden.land.revision() == 0);
    CHECK(MatchLandAccess::tracked_sky_bytes(hidden.land) == map_pixels);
    CHECK(MatchLandAccess::tracked_sky_capacity(hidden.land) >= map_pixels);
    CHECK(MatchLandAccess::pending_sky_patches(hidden.land) == 0);

    const std::int32_t x = art.width / 2;
    const std::int32_t y = hidden.run_top(true, 40) + 10;
    hidden.land.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(x), .y = Fixed::from_int(y)}, .crater_radius = 10});
    hidden.land.after_step(hidden.match.built->state);
    hidden.land.show_changes();
    // While not shown, the displayed collision is still tracked for a later
    // switch, but no frame patch is queued or exposed.
    CHECK(MatchLandAccess::pending_sky_patches(hidden.land) == 0);
    CHECK(hidden.land.terrain().pixels.empty());
    CHECK(MatchLandAccess::tracked_sky_bytes(hidden.land) == map_pixels);
    CHECK(MatchLandAccess::pending_sky_patches(hidden.land) == 0);

    hidden.land.set_sky_shadows(true);
    CHECK_FALSE(hidden.land.terrain().pixels.empty());
    CHECK(hidden.land.terrain().at(x, y).value_or(1) == 0);
    CHECK(hidden.land.revision() > 0);
    CHECK(MatchLandAccess::pending_sky_patches(hidden.land) == 0);
}

TEST_CASE("a restore overflow leaves the sky terrain mask in step with refreshed cells", "[game]") {
    Land land(true);
    const wh::renderer::ImageView art = land.land.view().art();
    const wh::renderer::match_view::BitMask collision = land.land.view().collision();
    std::int32_t ax = -1;
    std::int32_t ay = -1;
    std::int32_t bx = -1;
    std::int32_t by = -1;
    for (std::int32_t y = 20; y < art.height - 20 && ax < 0; y += 17) {
        for (std::int32_t x = 20; x < art.width - 20 && ax < 0; x += 19) {
            if (!collision.at(x, y)) {
                continue;
            }

            const auto cell =
                land.driver.restored_landscape_area({.left = x, .top = y, .right = x + 1, .bottom = y + 1});
            if (!cell) {
                continue;
            }

            for (std::int32_t cy = cell->top + 2; cy < cell->bottom - 2 && bx < 0; ++cy) {
                for (std::int32_t cx = cell->left + 2; cx < cell->right - 2; ++cx) {
                    if (collision.at(cx, cy) && (std::abs(cx - x) > 20 || std::abs(cy - y) > 20)) {
                        ax = x;
                        ay = y;
                        bx = cx;
                        by = cy;
                        break;
                    }
                }
            }
        }
    }

    REQUIRE(ax >= 0);
    REQUIRE(bx >= 0);
    const auto at = [&](std::int32_t x, std::int32_t y) { return land.land.terrain().at(x, y).value_or(0); };
    CHECK(at(ax, ay) != 0);
    CHECK(at(bx, by) != 0);

    // 256 edits at A fill the queue; the 257th at B is outside every queued
    // rectangle but inside a landscape cell the restore refreshes.
    for (int edit = 0; edit < 256; ++edit) {
        land.land.on_event(wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(ax), .y = Fixed::from_int(ay)},
                                                     .crater_radius = 1});
    }

    land.land.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(bx), .y = Fixed::from_int(by)}, .crater_radius = 1});
    const std::uint64_t before = land.land.revision();
    land.land.after_step(land.match.built->state);
    land.land.begin_frame();
    CHECK(land.land.revision() > before);
    CHECK(at(bx, by) == 0);
}

TEST_CASE("the sky terrain mask captures restored cells before later edits in the same cell", "[game]") {
    Land land(true);
    const wh::renderer::ImageView art = land.land.view().art();
    const wh::renderer::match_view::BitMask collision = land.land.view().collision();
    std::int32_t ax = -1;
    std::int32_t ay = -1;
    std::int32_t bx = -1;
    std::int32_t by = -1;
    for (std::int32_t y = 20; y < art.height - 20 && ax < 0; y += 17) {
        for (std::int32_t x = 20; x < art.width - 20 && ax < 0; x += 19) {
            if (!collision.at(x, y)) {
                continue;
            }

            const auto cell =
                land.driver.restored_landscape_area({.left = x, .top = y, .right = x + 1, .bottom = y + 1});
            if (!cell) {
                continue;
            }

            for (std::int32_t cy = cell->top + 2; cy < cell->bottom - 2 && bx < 0; ++cy) {
                for (std::int32_t cx = cell->left + 2; cx < cell->right - 2; ++cx) {
                    if (collision.at(cx, cy) && (std::abs(cx - x) > 20 || std::abs(cy - y) > 20)) {
                        ax = x;
                        ay = y;
                        bx = cx;
                        by = cy;
                        break;
                    }
                }
            }
        }
    }

    REQUIRE(ax >= 0);
    REQUIRE(bx >= 0);
    const auto at = [&](std::int32_t x, std::int32_t y) { return land.land.terrain().at(x, y).value_or(0); };
    REQUIRE(at(ax, ay) != 0);
    REQUIRE(at(bx, by) != 0);

    // Frame N restores crater A in the cell.
    land.land.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(ax), .y = Fixed::from_int(ay)}, .crater_radius = 1});
    land.land.after_step(land.match.built->state);
    land.land.show_changes();
    // The next step makes crater B in the same cell before the frame starts.
    land.land.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(bx), .y = Fixed::from_int(by)}, .crater_radius = 1});
    land.land.after_step(land.match.built->state);
    land.land.begin_frame();
    CHECK(at(ax, ay) == 0);
    CHECK(at(bx, by) != 0);

    // The following frame publishes B's captured cell.
    land.land.show_changes();
    land.land.begin_frame();
    CHECK(at(bx, by) == 0);
}

TEST_CASE("the sky terrain mask keeps the latest restore of a cell before the next frame", "[game]") {
    Land land(true);
    const wh::renderer::ImageView art = land.land.view().art();
    const wh::renderer::match_view::BitMask collision = land.land.view().collision();
    std::int32_t ax = -1;
    std::int32_t ay = -1;
    std::int32_t bx = -1;
    std::int32_t by = -1;
    for (std::int32_t y = 20; y < art.height - 20 && ax < 0; y += 17) {
        for (std::int32_t x = 20; x < art.width - 20 && ax < 0; x += 19) {
            if (!collision.at(x, y)) {
                continue;
            }

            const auto cell =
                land.driver.restored_landscape_area({.left = x, .top = y, .right = x + 1, .bottom = y + 1});
            if (!cell) {
                continue;
            }

            for (std::int32_t cy = cell->top + 2; cy < cell->bottom - 2 && bx < 0; ++cy) {
                for (std::int32_t cx = cell->left + 2; cx < cell->right - 2; ++cx) {
                    if (collision.at(cx, cy) && (std::abs(cx - x) > 20 || std::abs(cy - y) > 20)) {
                        ax = x;
                        ay = y;
                        bx = cx;
                        by = cy;
                        break;
                    }
                }
            }
        }
    }

    REQUIRE(ax >= 0);
    REQUIRE(bx >= 0);
    const auto at = [&](std::int32_t x, std::int32_t y) { return land.land.terrain().at(x, y).value_or(0); };
    REQUIRE(at(ax, ay) != 0);
    REQUIRE(at(bx, by) != 0);

    // End of frame N restores crater A's cell, snapshot before B.
    land.land.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(ax), .y = Fixed::from_int(ay)}, .crater_radius = 1});
    land.land.after_step(land.match.built->state);
    land.land.show_changes();

    // Before the next frame, the restore queue overflows and refreshes the
    // same cell from land that now has crater B too.
    for (int edit = 0; edit < 256; ++edit) {
        land.land.on_event(wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(ax), .y = Fixed::from_int(ay)},
                                                     .crater_radius = 1});
    }

    land.land.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(bx), .y = Fixed::from_int(by)}, .crater_radius = 1});
    land.land.after_step(land.match.built->state);
    const std::uint64_t before = land.land.revision();
    land.land.begin_frame();
    CHECK(land.land.revision() > before);
    CHECK(at(ax, ay) == 0);
    CHECK(at(bx, by) == 0);
}

TEST_CASE("an unchanged restore of the displayed sky terrain keeps its revision", "[game]") {
    Land land(true);
    const wh::renderer::ImageView art = land.land.view().art();
    const wh::renderer::match_view::BitMask collision = land.land.view().collision();
    std::int32_t ax = -1;
    std::int32_t ay = -1;
    for (std::int32_t y = 20; y < art.height - 20 && ax < 0; y += 17) {
        for (std::int32_t x = 20; x < art.width - 20; x += 19) {
            if (collision.at(x, y)) {
                ax = x;
                ay = y;
                break;
            }
        }
    }

    REQUIRE(ax >= 0);
    const auto at = [&](std::int32_t x, std::int32_t y) { return land.land.terrain().at(x, y).value_or(1); };
    REQUIRE(at(ax, ay) != 0);

    // A crater empties the cell and becomes the displayed terrain.
    land.land.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(ax), .y = Fixed::from_int(ay)}, .crater_radius = 1});
    land.land.after_step(land.match.built->state);
    land.land.show_changes();
    land.land.begin_frame();
    REQUIRE(at(ax, ay) == 0);

    // The same crater restored over already-empty displayed terrain queues
    // no patch and leaves the revision alone.
    const std::uint64_t before = land.land.revision();
    land.land.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(ax), .y = Fixed::from_int(ay)}, .crater_radius = 1});
    land.land.after_step(land.match.built->state);
    land.land.show_changes();
    CHECK(MatchLandAccess::pending_sky_patches(land.land) == 0);
    land.land.begin_frame();
    CHECK(land.land.revision() == before);
}

TEST_CASE("keeping the land restores its full art and masks after edits", "[game]") {
    Land land;
    const MatchLand::Saved saved = land.land.keep();
    const ImageView art = land.land.view().art();
    const std::int32_t x = art.width / 2;
    const std::int32_t y = land.run_top(true, 60) + 20;
    REQUIRE(land.at(x, y) != EMPTY);
    land.land.on_event(
        wh::sim::ExplosionEffects{.blast = {.x = Fixed::from_int(x), .y = Fixed::from_int(y)}, .crater_radius = 30});
    CHECK(land.at(x, y) == EMPTY);
    CHECK(land.land.keep().land != saved.land);

    land.land.put_back(saved);
    CHECK(land.at(x, y) != EMPTY);
    CHECK(land.land.keep().land == saved.land);
    // The display driver's cells have the restored art too.
    CHECK(land.land.terrain().pixels.empty());
}
