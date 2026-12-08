// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>

namespace wh::app {

// When the next frame of a loop whose frames don't wait for the screen's
// refresh starts: a frame's time after the last one started, so the loop
// draws no more frames than the screen shows.
class FramePace {
public:
    // Frames a second when the screen doesn't say how many it shows.
    static constexpr float FALLBACK_RATE = 60.0F;

    // When the frame after the one ending at `now_ns` starts, at `rate`
    // frames a second (FALLBACK_RATE when none is known): a frame's time
    // after the last frame's start; `now_ns` for the first frame, and for a
    // loop a frame or more behind, which goes on from there and doesn't
    // catch up.
    [[nodiscard]] std::uint64_t next_start_ns(std::uint64_t now_ns, std::optional<float> rate);

private:
    std::optional<std::uint64_t> start_ns_;
};

}  // namespace wh::app
