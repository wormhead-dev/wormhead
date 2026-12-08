// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer palette: the 256 colours the match's frame is shown with, as the
// display driver keeps them, and what changes them during a match: the three
// palette banks' colours (sprites 1..105, water 106..137, landscape 138..249,
// wh::assets::PaletteRegistry each), the flashes and the fade to black the
// frame applies, and the /h2so4 hue cycle. Also the two blend tables the driver
// builds from the banks.
#pragma once

#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/renderer/raster/blit.hh>

#include <array>
#include <cstdint>
#include <memory>

namespace wh::renderer {

using Palette = std::array<assets::Rgb, 256>;

// The match's three palette banks.
struct PaletteBanks {
    const assets::PaletteRegistry& sprites;
    const assets::PaletteRegistry& water;
    const assets::PaletteRegistry& landscape;
};

// Each colour the bank has added, from `colours`, into the palette; the others
// stay as they are.
void set_palette(Palette& palette, const assets::PaletteRegistry& bank, const Palette& colours);

// The bank's own colours, as a copy the fades and the hue cycle change.
[[nodiscard]] Palette bank_colours(const assets::PaletteRegistry& bank);

// Every colour from `first` to `last` moves toward `target` by `fraction`
// (16.16, kept to 0..1): c += ((target - c) * fraction) >> 16, each channel on
// its own byte.
void fade_toward(Palette& colours, std::uint8_t first, std::uint8_t last, std::int32_t fraction, assets::Rgb target);

// The three fractions the frame's fade reads, 16.16.
struct FadeState {
    std::int32_t to_black = 0;      // the larger of the match's fade and the engine's own
    std::int32_t water_flash = 0;
    std::int32_t screen_flash = 0;
};

// Each bank's colours whitened by the flashes and darkened by the fade, set
// into the palette: sprites white by the screen flash then black; water white
// by the water flash, white by the screen flash, then black; landscape white by
// the screen flash then black. WA.exe does it only when one of the three
// changed since the last time.
void apply_fade(Palette& palette, const PaletteBanks& banks, const FadeState& fade);

// Every colour from `first` to `last` turned `turn` steps round Windows'
// 240-step hue circle (through shlwapi's HLS, see hls.hh).
void rotate_hue(Palette& colours, std::uint8_t first, std::uint8_t last, std::uint32_t turn);

// The water bank's own colours turned `turn` steps round Windows' 240-step hue
// circle, set into the palette. WA.exe does it every 50th frame while /h2so4 is
// on, `turn` counting those times.
void apply_hue_cycle(Palette& palette, const assets::PaletteRegistry& water, std::uint32_t turn);

// The blend tables' red weight: 1 instead of 3 for the linear-light table when
// the driver's red weight is 1.
enum class RedWeight : std::uint8_t {
    NORMAL,
    REDUCED,
};

struct BlendTables {
    // The nearest colour to two colours' sum.
    BlendTable additive{};
    // The same in linear light.
    BlendTable linear_light{};
    // The sprites bank's nearest colour to dark green, the additive table's row
    // masked sprites take.
    std::uint8_t mask_row = 0;
};

// The driver's blend tables, from the colours the banks have added (black
// elsewhere). On the heap: 128 KiB.
[[nodiscard]] std::unique_ptr<BlendTables> build_blend_tables(const PaletteBanks& banks, RedWeight red_weight);

// The two tables alone, from the 256 colours the driver flattens the banks
// into; the mask row is left 0 (the bank version finds it).
[[nodiscard]] std::unique_ptr<BlendTables> blend_colours(const Palette& colours, RedWeight red_weight);

}  // namespace wh::renderer
