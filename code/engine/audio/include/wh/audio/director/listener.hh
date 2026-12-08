// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio listener and options -- what the frontend tells the director
// each presented frame: where the player's camera is, and the settings and
// host state that decide how loud the match is.
#pragma once

#include <wh/audio/classic/stereo.hh>

#include <cstdint>

namespace wh::audio {

// The camera the player sees: its centre (16.16) and the display's width
// in pixels.
struct Listener {
    classic::Point camera{};
    std::int32_t view_width = 640;
    friend bool operator==(const Listener&, const Listener&) = default;
};

struct AudioOptions {
    // The master volume, 16.16: WA.exe gives the sound system the smaller of
    // the engine's volume and 1 - its fade, and 0 while the window is in the
    // background.
    std::int32_t master_volume = 0x10000;
    // The stereo separation; 0 hears everything in the middle.
    std::int32_t stereo = 0;
    // No sound at all (Space played a recording to its end), or none before
    // this frame (the frame M marked, which the recording plays fast to; the
    // instant replay's end clears it).
    bool silent = false;
    std::uint32_t silent_until_frame = 0;
    // Every rate times multiplier / divisor (the instant replay's slow
    // motion).
    std::int32_t rate_divisor = 1;
    std::int32_t rate_multiplier = 1;
    // The /boing console command (on by default): the scheme's bounce
    // thuds.
    bool boing = true;
    // The music's share of the master volume, in percent.
    std::int32_t music_percent = 100;
    friend bool operator==(const AudioOptions&, const AudioOptions&) = default;
};

}  // namespace wh::audio
