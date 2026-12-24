// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/windows/monitors.hh>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

// NOLINTNEXTLINE(portability-restrict-system-includes): the test asks Windows for its primary monitor
#include <windows.h>

using wh::windows::monitor_path;

TEST_CASE("the primary monitor's path is Windows' device path for it, the same each time", "[app]") {
    void* primary = MonitorFromPoint(POINT{.x = 0, .y = 0}, MONITOR_DEFAULTTOPRIMARY);
    REQUIRE(primary != nullptr);
    const std::optional<std::string> path = monitor_path(primary);
    // A computer whose monitor says nothing of itself, as a server's basic
    // display can be, has no path.
    if (!path) {
        SKIP("Windows gives the primary monitor no device path");
    } else {
        CHECK(path->starts_with(R"(\\?\)"));
        CHECK(monitor_path(primary) == path);
    }
}

TEST_CASE("no monitor has no path", "[app]") { CHECK_FALSE(monitor_path(nullptr).has_value()); }
