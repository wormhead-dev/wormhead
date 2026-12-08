// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine -- the instant replay as the live engine and a recorded
// match's steps both play it: its fade over the display's ticks, which holds
// the engine while a reload waits for the screen to go black and while the
// first replay waits for it to lift, and the steps a fast replay takes an
// engine frame.
#pragma once

#include <cstdint>

namespace wh::match_engine {

// A whole 1.0 of a 16.16 fade: the screen black.
inline constexpr std::int32_t WHOLE_FADE = 0x10000;

// With Space in a replay, up to 50 more steps an engine frame.
inline constexpr std::int32_t FAST_STEPS = 50;

// What the replay's fade holds the engine for.
enum class ReplayHold : std::int32_t {
    TO_BLACK = -1,  // a reload waits for the screen to go black
    NONE = 0,
    FROM_BLACK = 1,  // the first replay waits for the screen to lift
};

struct ReplayFade {
    std::int32_t amount = 0;             // to black, 16.16
    ReplayHold hold = ReplayHold::NONE;

    // One display tick: the fade moves 3932 to black while a reload waits,
    // else back; the hold ends once the screen is black, or clear. True while
    // it still holds the engine.
    bool tick();

    friend bool operator==(const ReplayFade&, const ReplayFade&) = default;
};

}  // namespace wh::match_engine
