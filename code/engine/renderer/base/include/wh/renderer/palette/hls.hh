// SPDX-License-Identifier: GPL-3.0-or-later
// Windows' hue, luminance and saturation (shlwapi's ColorRGBToHLS and
// ColorHLSToRGB, on a 0..240 scale), which WA.exe's hue cycle calls. Checked
// against shlwapi on every colour and on every hue below 240 with luminance and
// saturation up to 240.
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <cstdint>

namespace wh::renderer {

struct Hls {
    std::int32_t hue = 0;  // 0..240; 160 for a grey
    std::int32_t luminance = 0;
    std::int32_t saturation = 0;

    friend bool operator==(const Hls&, const Hls&) = default;
};

[[nodiscard]] Hls rgb_to_hls(assets::Rgb colour);

// For hue 0..239, luminance and saturation 0..240. With no saturation
// Windows gives a grey only for hue 160, black for every other hue.
[[nodiscard]] assets::Rgb hls_to_rgb(const Hls& colour);

}  // namespace wh::renderer
