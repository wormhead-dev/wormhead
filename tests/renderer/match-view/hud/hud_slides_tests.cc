// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's HUD slides: the team panel's two slides and the
// replay clock's, which the match does not keep.
#include <wh/math/fixed.hh>
#include <wh/renderer/match_view/hud/hud_slides.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>

using wh::renderer::match_view::HudSlides;

namespace {

// Message DISPLAY_FRAME's step at a speed of 1.0: two-thirds of it.
constexpr std::int32_t STEP_AT_ONE = 43690;

}  // namespace

TEST_CASE("a match starts with the panel out of sight, kept in, wanted as the option says", "[hud-slides]") {
    const HudSlides wanted = wh::renderer::match_view::start_hud_slides(true);
    CHECK(wanted.panel == 0);
    CHECK(wanted.panel_wanted);
    CHECK(wanted.panel_out == wh::math::Fixed::ONE_RAW);
    CHECK(wanted.replay == 0);
    CHECK_FALSE(wh::renderer::match_view::start_hud_slides(false).panel_wanted);
}

TEST_CASE("a step keeps the panel out by 0xCCC while asked, and lets it back", "[hud-slides]") {
    HudSlides slides = wh::renderer::match_view::start_hud_slides(true);
    wh::renderer::match_view::step_hud_slides(slides, true);
    CHECK(slides.panel_out == wh::math::Fixed::ONE_RAW - 0xCCC);
    wh::renderer::match_view::step_hud_slides(slides, false);
    CHECK(slides.panel_out == wh::math::Fixed::ONE_RAW);  // within a step: it snaps
    slides.panel_out = 0x100;
    wh::renderer::match_view::step_hud_slides(slides, true);
    CHECK(slides.panel_out == 0);
    slides.panel_out = -0x2000;  // below the target: up a step
    wh::renderer::match_view::step_hud_slides(slides, true);
    CHECK(slides.panel_out == -0x2000 + 0xCCC);
}

TEST_CASE("a frame slides the panel by two-thirds of the speed, then the key toggles it", "[hud-slides]") {
    HudSlides slides = wh::renderer::match_view::start_hud_slides(true);
    wh::renderer::match_view::slide_hud(slides, wh::math::Fixed::ONE_RAW, false, false);
    CHECK(slides.panel == STEP_AT_ONE);
    wh::renderer::match_view::slide_hud(slides, wh::math::Fixed::ONE_RAW, true, false);
    CHECK(slides.panel == wh::math::Fixed::ONE_RAW);  // within the step it snaps; then the key
    CHECK_FALSE(slides.panel_wanted);
    wh::renderer::match_view::slide_hud(slides, wh::math::Fixed::ONE_RAW, false, false);
    CHECK(slides.panel == wh::math::Fixed::ONE_RAW - STEP_AT_ONE);
    wh::renderer::match_view::slide_hud(slides, wh::math::Fixed::ONE_RAW, false, false);
    CHECK(slides.panel == 0);
    // A slower frame moves less.
    slides.panel_wanted = true;
    wh::renderer::match_view::slide_hud(slides, wh::math::Fixed::ONE_RAW / 2, false, false);
    CHECK(slides.panel == STEP_AT_ONE / 2);
}

TEST_CASE("the replay clock jumps in and slides out by the frame's step", "[hud-slides]") {
    HudSlides slides = wh::renderer::match_view::start_hud_slides(false);
    wh::renderer::match_view::slide_hud(slides, wh::math::Fixed::ONE_RAW, false, true);
    CHECK(slides.replay == wh::math::Fixed::ONE_RAW);
    wh::renderer::match_view::slide_hud(slides, wh::math::Fixed::ONE_RAW / 4, false, false);
    CHECK(slides.replay == wh::math::Fixed::ONE_RAW - STEP_AT_ONE / 4);
    slides.replay = 0x1999;  // within 0x1999 it snaps
    wh::renderer::match_view::slide_hud(slides, 0, false, false);
    CHECK(slides.replay == 0);
    slides.replay = -5;  // below the target it snaps up
    wh::renderer::match_view::slide_hud(slides, 0, false, false);
    CHECK(slides.replay == 0);
}

TEST_CASE("the distances wrap the way the code's do", "[hud-slides]") {
    // INT_MIN's distance stays negative, so it snaps.
    HudSlides slides{.panel = std::numeric_limits<std::int32_t>::min(), .panel_wanted = false};
    wh::renderer::match_view::slide_hud(slides, 0, false, false);
    CHECK(slides.panel == 0);
}
