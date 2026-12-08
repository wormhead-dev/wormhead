// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/palette/hls.hh>

#include <algorithm>

namespace wh::renderer {

namespace {

constexpr std::int32_t HLS_MAX = 240;
constexpr std::int32_t RGB_MAX = 255;
constexpr std::int32_t SIXTH = HLS_MAX / 6;  // 40: one sixth of the hue circle
constexpr std::int32_t THIRD = HLS_MAX / 3;  // 80: the hue between two primaries
constexpr std::int32_t HALF = HLS_MAX / 2;
constexpr std::int32_t GREY_HUE = 160;

// One channel's level from where its hue lies between the two mid values.
std::int32_t hue_level(std::int32_t hue, std::int32_t low, std::int32_t high) {
    if (hue > HLS_MAX) {
        hue -= HLS_MAX;
    } else if (hue < 0) {
        hue += HLS_MAX;
    }

    if (hue < SIXTH) {
        return low + ((((high - low) * hue) + (SIXTH / 2)) / SIXTH);
    }

    if (hue < HALF) {
        return high;
    }

    if (hue < GREY_HUE) {
        return low + ((((high - low) * (GREY_HUE - hue)) + (SIXTH / 2)) / SIXTH);
    }

    return low;
}

std::uint8_t channel(std::int32_t level) { return static_cast<std::uint8_t>(((level * RGB_MAX) + HALF) / HLS_MAX); }

}  // namespace

// shlwapi's ColorRGBToHLS.
Hls rgb_to_hls(assets::Rgb colour) {
    const std::int32_t red = colour.red;
    const std::int32_t green = colour.green;
    const std::int32_t blue = colour.blue;
    const std::int32_t most = std::max({red, green, blue});
    const std::int32_t least = std::min({red, green, blue});
    const std::int32_t sum = most + least;
    const std::int32_t luminance = ((sum * HLS_MAX) + RGB_MAX) / (2 * RGB_MAX);
    if (most == least) {
        return {.hue = GREY_HUE, .luminance = luminance, .saturation = 0};
    }

    const std::int32_t delta = most - least;
    const std::int32_t spread = luminance <= HALF ? sum : (2 * RGB_MAX) - sum;
    const std::int32_t saturation = ((spread / 2) + (delta * HLS_MAX)) / spread;
    const auto distance = [&](std::int32_t value) { return ((delta / 2) + ((most - value) * SIXTH)) / delta; };
    std::int32_t hue = 0;

    if (red == most) {
        hue = distance(blue) - distance(green);
    } else if (green == most) {
        hue = THIRD + distance(red) - distance(blue);
    } else {
        hue = (2 * THIRD) + distance(green) - distance(red);
    }

    // Only the red case goes below 0; no case goes past 240.
    if (hue < 0) {
        hue += HLS_MAX;
    }

    return {.hue = hue, .luminance = luminance, .saturation = saturation};
}

// shlwapi's ColorHLSToRGB.
assets::Rgb hls_to_rgb(const Hls& colour) {
    if (colour.saturation == 0) {
        if (colour.hue != GREY_HUE) {
            return {};
        }

        const auto grey = static_cast<std::uint8_t>(colour.luminance * RGB_MAX / HLS_MAX);
        return {.red = grey, .green = grey, .blue = grey};
    }

    const std::int32_t high =
        colour.luminance > HALF
            ? colour.saturation + colour.luminance - (((colour.saturation * colour.luminance) + HALF) / HLS_MAX)
            : (((colour.saturation + HLS_MAX) * colour.luminance) + HALF) / HLS_MAX;
    const std::int32_t low = (colour.luminance * 2) - high;
    return {.red = channel(hue_level(colour.hue + THIRD, low, high)),
            .green = channel(hue_level(colour.hue, low, high)),
            .blue = channel(hue_level(colour.hue - THIRD, low, high))};
}

}  // namespace wh::renderer
