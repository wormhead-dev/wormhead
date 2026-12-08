// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>

namespace wh::sdl {

// Milliseconds since SDL started, as SDL_GetTicks counts them.
[[nodiscard]] std::uint64_t ticks();
// Nanoseconds since SDL started, as SDL_GetTicksNS counts them.
[[nodiscard]] std::uint64_t ticks_ns();
// Back once ticks_ns has reached `ns`: at once when it has already.
void sleep_until_ns(std::uint64_t ns);

// A day of the calendar: its month, 1 to 12, and its day, 1 to 31.
struct CalendarDay {
    std::int32_t month = 1;
    std::int32_t day = 1;

    friend bool operator==(const CalendarDay&, const CalendarDay&) = default;
};

// Today, in the system's local time (SDL_GetCurrentTime): none when the
// clock can't be read.
[[nodiscard]] std::optional<CalendarDay> local_day();

// Now, as the seconds since 1970 in UTC that C's time() counts
// (SDL_GetCurrentTime): none when the clock can't be read.
[[nodiscard]] std::optional<std::int64_t> utc_seconds();

}  // namespace wh::sdl
