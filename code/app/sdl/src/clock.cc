// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/clock.hh>

#include <SDL3/SDL_time.h>
#include <SDL3/SDL_timer.h>

#include <cstdint>
#include <optional>

namespace wh::sdl {

std::uint64_t ticks() { return SDL_GetTicks(); }

std::uint64_t ticks_ns() { return SDL_GetTicksNS(); }

void sleep_until_ns(std::uint64_t ns) {
    const std::uint64_t now = SDL_GetTicksNS();
    if (ns > now) {
        SDL_DelayPrecise(ns - now);
    }
}

std::optional<CalendarDay> local_day() {
    SDL_Time now = 0;
    SDL_DateTime date{};
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &date, true)) {
        return std::nullopt;
    }

    return CalendarDay{.month = date.month, .day = date.day};
}

std::optional<std::int64_t> utc_seconds() {
    constexpr std::int64_t NS_A_SECOND = 1'000'000'000;
    SDL_Time now = 0;
    if (!SDL_GetCurrentTime(&now)) {
        return std::nullopt;
    }

    return now / NS_A_SECOND;
}

}  // namespace wh::sdl
