// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>

namespace wh::game {

struct PictureSize {
    std::int32_t width = 0;
    std::int32_t height = 0;

    friend constexpr bool operator==(const PictureSize&, const PictureSize&) = default;
};

// The pictures a match is drawn on: its world's, and the one WA's HUD is
// drawn on when it has its own, which is shown over the world's and may be
// shown larger or smaller than it. Without one the HUD is on the world's
// picture, as on WA.exe's screen.
struct PictureSizes {
    // The index a HUD's own picture is clear in, where the world's shows
    // under it: the one WA's display keeps out of every bank of its palette,
    // so nothing is drawn in it.
    static constexpr std::uint8_t HUD_CLEAR = 255;

    PictureSize world;
    std::optional<PictureSize> hud;

    friend constexpr bool operator==(const PictureSizes&, const PictureSizes&) = default;
};

}  // namespace wh::game
