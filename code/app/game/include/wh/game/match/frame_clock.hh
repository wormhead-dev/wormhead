// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::game {

// A clock against the app's milliseconds that counts a tick every FRAME_MS,
// the 50 a second WA's engine runs: a match's display ticks and the time
// between its frames, and the menu stage's frames. It counts the whole ticks
// of a gap up to MOST_GAP_MS; a longer gap, or time that went back, sets it
// to now with none, so nothing races ahead after a stall.
class FrameClock {
public:
    static constexpr std::uint64_t FRAME_MS = 20;
    static constexpr std::uint64_t MOST_GAP_MS = 250;

    // The engine frames due by `now_ms`. The first time starts the clock,
    // with none due.
    [[nodiscard]] std::size_t advance(std::uint64_t now_ms);

    // How far the last advance's time was past the frame before it, in 16.16
    // of a frame: a picture drawn then shows the match that far on toward its
    // next frame. 0 until the clock has started.
    [[nodiscard]] std::int32_t toward_next() const { return toward_next_; }

    // The app's milliseconds from the advance before the last to the last; 0
    // on the first, and when the time went back.
    [[nodiscard]] std::uint64_t passed_ms() const { return passed_ms_; }

private:
    // The time of the last frame counted.
    std::optional<std::uint64_t> clock_ms_;
    std::optional<std::uint64_t> last_ms_;
    std::uint64_t passed_ms_ = 0;
    std::int32_t toward_next_ = 0;
};

}  // namespace wh::game
