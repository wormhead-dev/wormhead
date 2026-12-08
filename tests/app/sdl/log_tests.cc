// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/log.hh>

#include <support/captured_logs.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_log.h>

#include <spdlog/common.h>

#include <vector>

using wh::testing::CapturedLogs;
using wh::testing::Logged;

namespace {

// SDL's log output is process-wide too; the forward puts it back as it goes.
class ForwardedSdlLogs {
public:
    ForwardedSdlLogs() { wh::sdl::forward_logs_to_spdlog(); }

    ForwardedSdlLogs(const ForwardedSdlLogs&) = delete;
    ForwardedSdlLogs& operator=(const ForwardedSdlLogs&) = delete;
    ForwardedSdlLogs(ForwardedSdlLogs&&) = delete;
    ForwardedSdlLogs& operator=(ForwardedSdlLogs&&) = delete;

    ~ForwardedSdlLogs() {
        SDL_SetLogOutputFunction(SDL_GetDefaultLogOutputFunction(), nullptr);
        SDL_ResetLogPriorities();
    }
};

void sdl_log(SDL_LogPriority priority, const char* text) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): SDL's log functions are printf-style
    SDL_LogMessage(SDL_LOG_CATEGORY_APPLICATION, priority, "%s", text);
}

}  // namespace

TEST_CASE("SDL's messages reach spdlog at their own level", "[sdl]") {
    const CapturedLogs logs;
    const ForwardedSdlLogs forwarded;
    sdl_log(SDL_LOG_PRIORITY_ERROR, "an error");
    sdl_log(SDL_LOG_PRIORITY_WARN, "a warning");
    sdl_log(SDL_LOG_PRIORITY_INFO, "a note");

    const std::vector<Logged> expected = {
        {.level = spdlog::level::err, .text = "SDL: an error"},
        {.level = spdlog::level::warn, .text = "SDL: a warning"},
        {.level = spdlog::level::info, .text = "SDL: a note"},
    };
    CHECK(logs.logged() == expected);
}
