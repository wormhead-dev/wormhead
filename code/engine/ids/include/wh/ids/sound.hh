// SPDX-License-Identifier: GPL-3.0-or-later
// What the match wants heard, named the way the match names it: an effect
// sample, or a line one team says. wh-sim's sound cues carry it and
// wh-audio's banks resolve it to a sample, so it lives here with the ids it
// is made of (sound_ids.hh).
#pragma once

#include <wh/ids/sound_ids.hh>

#include <cstdint>
#include <variant>

namespace wh::ids {

// A team's line: the team as WA.exe numbers it (1 for the first) and the
// category its speech table is read with.
struct SpeechLine {
    std::uint8_t team = 0;
    SpeechCategory line = SpeechCategory::AMAZING;
    friend bool operator==(const SpeechLine&, const SpeechLine&) = default;
};

using Sound = std::variant<EffectSample, SpeechLine>;

}  // namespace wh::ids
