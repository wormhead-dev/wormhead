// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/match_zoom.hh>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <limits>

using wh::app::MatchZoom;

namespace {

constexpr std::uint64_t LONG_MS = 10'000;

double scale_at(double notch) { return std::exp2(notch / MatchZoom::NOTCHES_A_DOUBLING); }

// A zoom and the app's clock.
struct Zoom {
    MatchZoom zoom;
    std::uint64_t now_ms = 0;

    Zoom() { zoom.advance(now_ms); }

    void wait(std::uint64_t ms) {
        now_ms += ms;
        zoom.advance(now_ms);
    }

    // At the notch it goes to.
    double settled() {
        wait(LONG_MS);
        return zoom.scale();
    }
};

}  // namespace

TEST_CASE("a match starts unzoomed, a screen pixel a pixel", "[app]") {
    const MatchZoom zoom;
    CHECK_FALSE(zoom.zoomed());
    CHECK(zoom.scale() == 1.0);
}

TEST_CASE("a notch is a quarter of a doubling, which the scale shown eases to", "[app]") {
    Zoom zoom;
    zoom.zoom.step(1);
    // The step shows from the next advance on.
    CHECK(zoom.zoom.scale() == 1.0);

    zoom.wait(static_cast<std::uint64_t>(MatchZoom::EASE_MS));
    CHECK(zoom.zoom.zoomed());
    CHECK(zoom.zoom.scale() == Catch::Approx(scale_at(1.0 - std::exp(-1.0))));
    CHECK(zoom.settled() == scale_at(1.0));

    // Four notches are twice as large.
    zoom.zoom.step(3);
    CHECK(zoom.settled() == 2.0);
}

TEST_CASE("a zoom stops at eight times as large, and back out at a screen pixel a pixel", "[app]") {
    Zoom zoom;
    zoom.zoom.step(0);
    CHECK(zoom.settled() == 1.0);
    zoom.zoom.step(MatchZoom::MOST_NOTCH + 1);
    CHECK(zoom.settled() == 8.0);
    zoom.zoom.step(std::numeric_limits<std::int32_t>::max());
    CHECK(zoom.settled() == 8.0);
    zoom.zoom.step(-1);
    CHECK(zoom.settled() == scale_at(MatchZoom::MOST_NOTCH - 1));
    zoom.zoom.step(std::numeric_limits<std::int32_t>::min());
    CHECK(zoom.settled() == 1.0);
    CHECK_FALSE(zoom.zoom.zoomed());
}

TEST_CASE("a clock that goes back eases nothing", "[app]") {
    Zoom zoom;
    zoom.wait(LONG_MS);
    zoom.zoom.step(1);
    zoom.now_ms = 0;
    zoom.zoom.advance(zoom.now_ms);
    CHECK(zoom.zoom.scale() == 1.0);
}

TEST_CASE("a way held zooms a notch at once, then on at a steady rate, and let go on to the next notch", "[app]") {
    // Past the delay, notches as fast as HELD_NOTCHES_A_SECOND: 3.6 more.
    constexpr std::uint64_t MOVING_MS = 450;

    Zoom zoom;
    zoom.zoom.hold(MatchZoom::Way::CLOSER, true);
    zoom.wait(MatchZoom::HOLD_DELAY_MS);
    zoom.wait(MOVING_MS);
    // The other way let go does nothing.
    zoom.zoom.hold(MatchZoom::Way::FARTHER, false);
    zoom.zoom.hold(MatchZoom::Way::CLOSER, false);
    // 1 + 3.6 goes on to 5.
    CHECK(zoom.settled() == scale_at(5.0));

    // Out, a notch, then 2 more in a quarter of a second, to the notch at
    // 2, held a while at its notch.
    zoom.zoom.hold(MatchZoom::Way::FARTHER, true);
    zoom.wait(MatchZoom::HOLD_DELAY_MS + 250);
    zoom.zoom.hold(MatchZoom::Way::FARTHER, false);
    CHECK(zoom.settled() == scale_at(2.0));

    // Let go before the delay: the notch alone.
    zoom.zoom.hold(MatchZoom::Way::CLOSER, true);
    zoom.wait(MatchZoom::HOLD_DELAY_MS - 1);
    zoom.zoom.hold(MatchZoom::Way::CLOSER, false);
    CHECK(zoom.settled() == scale_at(3.0));
}

TEST_CASE("a way held long goes no further than the zoom does", "[app]") {
    Zoom zoom;
    zoom.zoom.hold(MatchZoom::Way::CLOSER, true);
    CHECK(zoom.settled() == 8.0);
    zoom.zoom.hold(MatchZoom::Way::CLOSER, false);
    zoom.zoom.hold(MatchZoom::Way::FARTHER, true);
    CHECK(zoom.settled() == 1.0);
    zoom.zoom.hold(MatchZoom::Way::FARTHER, false);
    CHECK(zoom.settled() == 1.0);
}
