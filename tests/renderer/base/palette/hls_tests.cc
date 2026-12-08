// SPDX-License-Identifier: GPL-3.0-or-later
// Windows' HLS conversions: values shlwapi gives, taken from Windows 11's
// shlwapi.dll (every colour was checked against it).
#include <wh/renderer/palette/hls.hh>

#include <catch2/catch_test_macros.hpp>

#include <utility>
#include <vector>

using wh::assets::Rgb;
using wh::renderer::Hls;

TEST_CASE("colours to hue, luminance and saturation as shlwapi gives them", "[hls]") {
    const std::vector<std::pair<Rgb, Hls>> cases{
        {{0, 0, 0}, {160, 0, 0}},         {{255, 255, 255}, {160, 240, 0}},   {{128, 128, 128}, {160, 120, 0}},
        {{255, 0, 0}, {0, 120, 240}},     {{0, 255, 0}, {80, 120, 240}},      {{0, 0, 255}, {160, 120, 240}},
        {{200, 30, 90}, {226, 108, 177}}, {{20, 180, 60}, {90, 94, 192}},     {{10, 20, 250}, {158, 122, 230}},
        {{250, 240, 10}, {38, 122, 230}}, {{120, 130, 200}, {155, 151, 101}}, {{3, 2, 1}, {20, 2, 120}},
    };

    for (const auto& [colour, hls] : cases) {
        CAPTURE(colour.red, colour.green, colour.blue);
        CHECK(wh::renderer::rgb_to_hls(colour) == hls);
    }
}

TEST_CASE("hue, luminance and saturation to colours as shlwapi gives them", "[hls]") {
    const std::vector<std::pair<Hls, Rgb>> cases{
        {{0, 120, 240}, {255, 0, 0}},
        {{80, 60, 240}, {0, 128, 0}},
        {{200, 180, 100}, {218, 165, 218}},
        {{239, 10, 5}, {11, 11, 11}},
        {{100, 240, 240}, {255, 255, 255}},
        // No saturation: grey for hue 160 only.
        {{160, 100, 0}, {106, 106, 106}},
        {{40, 100, 0}, {0, 0, 0}},
        {{30, 0, 200}, {0, 0, 0}},
    };

    for (const auto& [hls, colour] : cases) {
        CAPTURE(hls.hue, hls.luminance, hls.saturation);
        CHECK(wh::renderer::hls_to_rgb(hls) == colour);
    }
}
