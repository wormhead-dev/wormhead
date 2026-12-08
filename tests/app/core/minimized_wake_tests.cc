// SPDX-License-Identifier: GPL-3.0-or-later
#include <minimized_wake.hh>

#include <wh/game/match/frame_clock.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::app::minimized_wake;

namespace {

constexpr std::uint64_t NOW_MS = 12'345;

}  // namespace

TEST_CASE("a minimized window's menu waits for an event however long it takes", "[minimized_wake]") {
    CHECK_FALSE(minimized_wake(NOW_MS, false).has_value());
}

TEST_CASE("a minimized window with a match or a game's players to serve wakes a frame on", "[minimized_wake]") {
    CHECK(minimized_wake(NOW_MS, true) == NOW_MS + wh::game::FrameClock::FRAME_MS);
}
