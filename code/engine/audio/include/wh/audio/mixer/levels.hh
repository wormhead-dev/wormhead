// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio levels -- loudness and pan in DirectSound's units, hundredths of
// a decibel (millibels), which is what WA.exe computes (from its own table)
// and what was compared with WA.exe's, and the linear gains the mixer
// multiplies by. The conversion is DirectSound's documented law:
// gain = 10^(millibels / 2000), with -10000 or less silent; a pan attenuates
// the other side by its size (a positive pan quietens the left).
//
// Integer arithmetic throughout, so a mix is the same on every compiler.
#pragma once

#include <cstdint>

namespace wh::audio {

inline constexpr std::int32_t SILENT_MILLIBELS = -10000;  // DSBVOLUME_MIN
inline constexpr std::int32_t FULL_MILLIBELS = 0;         // DSBVOLUME_MAX
inline constexpr std::int32_t PAN_LIMIT_MILLIBELS = 10000;  // DSBPAN_RIGHT; -10000 is DSBPAN_LEFT

// A linear gain in 1.15 fixed point: 32768 is unity.
inline constexpr std::int32_t UNITY_GAIN = 0x8000;

// 10^(millibels / 2000) in 1.15, rounded to nearest; 0 at -10000 or below,
// unity at 0 or above.
[[nodiscard]] std::int32_t linear_gain(std::int32_t millibels);

struct StereoGain {
    std::int32_t left = 0;
    std::int32_t right = 0;
    friend bool operator==(const StereoGain&, const StereoGain&) = default;
};

// The gain of each side for a level and a pan (both millibels, clamped to
// DirectSound's ranges): the pan's attenuation adds to the level's on the
// side it turns away from.
[[nodiscard]] StereoGain stereo_gain(std::int32_t level, std::int32_t pan);

}  // namespace wh::audio
