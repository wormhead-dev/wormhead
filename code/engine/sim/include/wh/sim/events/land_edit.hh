// SPDX-License-Identifier: GPL-3.0-or-later
// The landscape's art follows the match's edits of its collision mask: a
// frontend redraws what the match cut out of the landscape or landed on it.
// Craters come with ExplosionEffects.
#pragma once

#include <cstdint>

namespace wh::sim {

// The landscape's cut shape of `type` cut with its
// hotspot on pixel (x, y): the Blow Torch's, the Fire Punch's, the
// Kamikaze's and the Pneumatic Drill's holes, a burrowing shot's, a fire's
// scorch marks.
struct LandCut {
    std::int32_t type = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    friend bool operator==(const LandCut&, const LandCut&) = default;
};

enum class LandImageKind : std::uint8_t {
    GIRDER,  // the cursor's target image of the handle
    ARROW,  // the aim arrow of the sector
};

// A picture landed as landscape, centred on pixel (x, y).
struct LandImaged {
    LandImageKind kind = LandImageKind::GIRDER;
    std::int32_t index = 0;  // the girder's handle, or the arrow's sector
    std::int32_t x = 0;
    std::int32_t y = 0;
    friend bool operator==(const LandImaged&, const LandImaged&) = default;
};

// The zone closed a step: the land inside its span of columns remains,
// from `left` up to but not including `right`, and the land outside it is
// cleared.
struct ZoneCut {
    std::int32_t left = 0;
    std::int32_t right = 0;
    friend bool operator==(const ZoneCut&, const ZoneCut&) = default;
};

}  // namespace wh::sim
