// SPDX-License-Identifier: GPL-3.0-or-later
#include <minimized_wake.hh>

#include <wh/game/match/frame_clock.hh>

namespace wh::app {

std::optional<std::uint64_t> minimized_wake(std::uint64_t now_ms, bool served) {
    if (!served) {
        return std::nullopt;
    }

    return now_ms + game::FrameClock::FRAME_MS;
}

}  // namespace wh::app
