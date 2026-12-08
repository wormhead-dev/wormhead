// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::classic::Ambience -- the match's ambient loops, which WA.exe
// eases with the camera's update after the frame's steps: the water's
// gurgle while worms drown, the crowd during an instant replay or when the
// game calls for it, and the morse while the message board holds a line
// three times as long. Their levels are not part of the match's state, so
// the director keeps them.
#pragma once

#include <cstdint>

namespace wh::audio::classic {

// What the loops follow, read from the match after its steps.
struct AmbientState {
    std::int32_t drowning_worms = 0;
    bool replaying = false;           // an instant replay is showing
    bool replay_hurried = false;      // its slow motion was cut short
    bool crowd_called = false;        // the match called for the crowd
    bool board_long_hold = false;     // the message board holds a line three times as long
    friend bool operator==(const AmbientState&, const AmbientState&) = default;
};

// This frame's volumes (16.16): 0 stops a loop.
struct AmbientVolumes {
    std::int32_t underwater = 0;
    std::int32_t crowd = 0;
    std::int32_t morse = 0;
    friend bool operator==(const AmbientVolumes&, const AmbientVolumes&) = default;
};

// `value` moved toward `target` by a tenth of the gap (6553 / 65536,
// rounded toward zero) or `least_step`, whichever is more, and onto it once
// that close.
[[nodiscard]] std::int32_t smooth_approach(std::int32_t value, std::int32_t target, std::int32_t least_step);

class Ambience {
public:
    // One frame's easing.
    [[nodiscard]] AmbientVolumes update(const AmbientState& state);

    [[nodiscard]] const AmbientVolumes& volumes() const { return volumes_; }

    // The match was rebuilt from a snapshot: the crowd's level and target
    // start again from 0. The water's and the morse's carry on.
    void manager_rebuilt();

private:
    AmbientVolumes volumes_{};
    std::int32_t crowd_target_ = 0;
};

}  // namespace wh::audio::classic
