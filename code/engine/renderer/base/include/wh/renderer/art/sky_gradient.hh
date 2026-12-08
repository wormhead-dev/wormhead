// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's sky gradient, as the game builds it while a match loads, from
// the theme's gradient.img, a colour key of a few columns:
// - the fast path: the stock map height and room in the landscape's bank,
//   and gradient.img itself is the sky;
// - otherwise seven colours sampled down the key, the first then taken as the
//   landscape bank's nearest colour, a 64-wide ramp between them over the
//   map's height and the 220 rows above it, dithered into that bank along a
//   Hilbert curve.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace wh::renderer {

// A colour in 8.8 fixed point per channel (WA.exe's 48-bit colours: the
// 8-bit channel is the high byte).
struct Colour48 {
    std::uint16_t red = 0;
    std::uint16_t green = 0;
    std::uint16_t blue = 0;

    friend bool operator==(const Colour48&, const Colour48&) = default;
};

inline constexpr std::size_t SKY_STOP_COUNT = 7;
// The rows the ramp runs above the map's top.
inline constexpr std::int32_t SKY_OVERSCAN = 220;
// The stock map's height: at it, with room in the landscape's bank,
// gradient.img itself is the sky.
inline constexpr std::int32_t STOCK_MAP_HEIGHT = 0x2B8;
// The ramp's width: one Hilbert tile.
inline constexpr std::uint16_t SKY_RAMP_WIDTH = 64;

using SkyStops = std::array<Colour48, SKY_STOP_COUNT>;

// The nearest colour `bank` has added to `colour` by 3|dR| + 5|dG| + 2|dB| in
// 8.8, the first on a tie, skipping index 0; 0 when it has none.
[[nodiscard]] std::uint8_t nearest_index(const assets::PaletteRegistry& bank, Colour48 colour);

// The seven stops: each the mean of the 8 by 2 box at the left of rows
// (height - 2) * k / 6 and the one below, through `colours` (the throwaway
// registry gradient.img was read into). A pixel whose index `colours` does
// not hold keeps the colour before it.
[[nodiscard]] SkyStops sample_sky_stops(const assets::Image& gradient, const assets::PaletteRegistry& colours);

// One colour per row: the stops interpolated over `height` rows in six
// segments, each channel clamped to 0..0xFF00. Under six rows there are no
// segments and no rows (WA.exe's ramp is at least 220 rows).
[[nodiscard]] std::vector<Colour48> sky_ramp(const SkyStops& stops, std::int32_t height);

// A Riemersma dither over a sky_ramp_width-wide picture whose row y is
// `rows[y]`: each pixel the nearest colour of `bank` to its colour bent by the
// weighted errors of the last 64 pixels along the curve.
[[nodiscard]] assets::Image dither_sky(std::span<const Colour48> rows, const assets::PaletteRegistry& bank);

struct SkyGradient {
    // What the sky draws (gradient.img or the dithered ramp).
    std::optional<assets::Image> picture{};
    // Gradient.img in the bank when its whole palette fit; the banded sky reads
    // its colours first.
    std::optional<assets::Image> source{};
};

// The sky's part of a match's loading. `bank_used_before` is the landscape
// bank's count before back.spr and debris.spr; `map_height` the land's art's.
// Without a level archive or gradient.img there is no sky (WA.exe faults on the
// latter).
[[nodiscard]] SkyGradient build_sky_gradient(const assets::DirArchive* level, assets::PaletteRegistry& bank,
                                             std::size_t bank_used_before, std::int32_t map_height);

}  // namespace wh::renderer
