// SPDX-License-Identifier: GPL-3.0-or-later
// Waiting for the network in a test, without waiting forever.
#pragma once

#include <chrono>
#include <functional>
#include <thread>

namespace wh::test {

// Asks `done` again and again, as the app's frames would, until it says yes:
// for five seconds and at least 50 asks, and never past thirty seconds.
// Whether it said yes. The count keeps one stalled frame from ending a wait
// early; the thirty seconds end a wait that never comes true well before
// ctest's limit, even when every frame is slow.
[[nodiscard]] inline bool until(const std::function<bool()>& done) {
    constexpr auto MOST_TIME = std::chrono::seconds(5);
    constexpr auto HARD_LIMIT = std::chrono::seconds(30);
    constexpr int FEWEST_ASKS = 50;

    const auto started = std::chrono::steady_clock::now();
    for (int asked = 1; !done(); ++asked) {
        const auto waited = std::chrono::steady_clock::now() - started;
        if ((asked >= FEWEST_ASKS && waited > MOST_TIME) || waited > HARD_LIMIT) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

// Keeps a test's clock, which goes a frame at a time, from outrunning real
// connections. A small message may wait on the machine's network for up to a
// fifth of a second, and frames that cost next to nothing would let minutes of
// the test's time go by meanwhile, which a match takes for a lost player.
class FramePace {
public:
    // A frame's least time: what a round is played at, or longer while others
    // do what takes the machine's time, as setting a match up.
    explicit FramePace(std::chrono::microseconds least_time = std::chrono::microseconds(200))
        : least_time_(least_time) {}

    // Once a frame: returns when the frame has taken its least time.
    void frame() {
        while (std::chrono::steady_clock::now() - last_ < least_time_) {
            std::this_thread::yield();
        }

        last_ = std::chrono::steady_clock::now();
    }

private:
    std::chrono::microseconds least_time_;
    std::chrono::steady_clock::time_point last_;
};

}  // namespace wh::test
