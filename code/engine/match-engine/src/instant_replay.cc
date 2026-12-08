// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/instant_replay.hh>

#include <algorithm>

namespace wh::match_engine {

namespace {

// The replay's fade moves this far a display tick.
constexpr std::int32_t REPLAY_FADE_STEP = 3932;

}  // namespace

bool ReplayFade::tick() {
    amount = hold == ReplayHold::TO_BLACK ? std::min(amount + REPLAY_FADE_STEP, WHOLE_FADE)
                                          : std::max(amount - REPLAY_FADE_STEP, 0);

    if ((hold == ReplayHold::TO_BLACK && amount == WHOLE_FADE) || (hold == ReplayHold::FROM_BLACK && amount == 0)) {
        hold = ReplayHold::NONE;
    }

    return hold != ReplayHold::NONE;
}

}  // namespace wh::match_engine
