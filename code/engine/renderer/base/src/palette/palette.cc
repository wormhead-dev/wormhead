// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/palette/palette.hh>

#include <palette/linear_light.hh>

#include <wh/renderer/palette/hls.hh>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <initializer_list>
#include <optional>

namespace wh::renderer {

namespace {

constexpr assets::Rgb WHITE{.red = 0xFF, .green = 0xFF, .blue = 0xFF};
constexpr assets::Rgb BLACK{};
constexpr std::int32_t WHOLE_FRACTION = 0x10000;
constexpr std::int32_t FRACTION_SHIFT = 16;
constexpr std::uint32_t HUE_STEPS = 240;

// One channel moved toward its target: the product shifted down, its low byte
// added.
std::uint8_t toward(std::uint8_t channel, std::uint8_t target, std::int32_t fraction) {
    const std::int32_t step = ((target - channel) * fraction) >> FRACTION_SHIFT;
    return static_cast<std::uint8_t>(channel + step);
}

// The blend tables' nearest colour, which the game searches five at a time:
// indices 1..255 by red_weight |dR| + 5|dG| + 2|dB|, the first on a tie.
std::uint8_t nearest(const Palette& colours, assets::Rgb target, std::int32_t red_weight) {
    constexpr std::int32_t GREEN_WEIGHT = 5;
    constexpr std::int32_t BLUE_WEIGHT = 2;
    constexpr std::int32_t FARTHER_THAN_ANY = 10000000;
    std::int32_t best = FARTHER_THAN_ANY;
    std::uint8_t found = 0;

    for (std::size_t index = 1; index < colours.size(); ++index) {
        const assets::Rgb& colour = colours[index];
        const std::int32_t distance = (red_weight * std::abs(colour.red - target.red)) +
                                      (GREEN_WEIGHT * std::abs(colour.green - target.green)) +
                                      (BLUE_WEIGHT * std::abs(colour.blue - target.blue));
        if (distance < best) {
            best = distance;
            found = static_cast<std::uint8_t>(index);
        }
    }

    return found;
}

std::uint8_t added_channel(std::uint8_t first, std::uint8_t second) {
    constexpr std::int32_t CHANNEL_MAX = 0xFF;
    return static_cast<std::uint8_t>(std::min(first + second, CHANNEL_MAX));
}

// Two channels added in linear light and taken back with ceil(x^(1/2.2) * 255)
std::uint8_t linear_channel(std::uint8_t first, std::uint8_t second) {
    constexpr double INVERSE_GAMMA = 1.0 / 2.2;
    constexpr double CHANNEL_MAX = 255.0;
    constexpr int LIGHT_SCALE = -32;
    const std::uint32_t light = palette_data::LINEAR_LIGHT[first] + palette_data::LINEAR_LIGHT[second];
    const double level =
        std::ceil(std::pow(std::ldexp(static_cast<double>(light), LIGHT_SCALE), INVERSE_GAMMA) * CHANNEL_MAX);
    return static_cast<std::uint8_t>(level);
}

}  // namespace

void set_palette(Palette& palette, const assets::PaletteRegistry& bank, const Palette& colours) {
    for (const std::uint8_t index : bank.added()) {
        palette[index] = colours[index];
    }
}

Palette bank_colours(const assets::PaletteRegistry& bank) {
    Palette colours{};
    for (std::size_t index = 0; index < colours.size(); ++index) {
        colours[index] = bank.colour(static_cast<std::uint8_t>(index));
    }

    return colours;
}

void fade_toward(Palette& colours, std::uint8_t first, std::uint8_t last, std::int32_t fraction, assets::Rgb target) {
    const std::int32_t kept = std::clamp(fraction, 0, WHOLE_FRACTION);

    for (std::size_t index = first; index <= last; ++index) {
        assets::Rgb& colour = colours[index];
        colour = {.red = toward(colour.red, target.red, kept),
                  .green = toward(colour.green, target.green, kept),
                  .blue = toward(colour.blue, target.blue, kept)};
    }
}

void apply_fade(Palette& palette, const PaletteBanks& banks, const FadeState& fade) {
    const auto faded = [&](const assets::PaletteRegistry& bank, std::initializer_list<std::int32_t> whitenings) {
        Palette colours = bank_colours(bank);

        for (const std::int32_t fraction : whitenings) {
            fade_toward(colours, bank.first_index(), bank.last_index(), fraction, WHITE);
        }

        fade_toward(colours, bank.first_index(), bank.last_index(), fade.to_black, BLACK);
        set_palette(palette, bank, colours);
    };
    faded(banks.sprites, {fade.screen_flash});
    faded(banks.water, {fade.water_flash, fade.screen_flash});
    faded(banks.landscape, {fade.screen_flash});
}

void rotate_hue(Palette& colours, std::uint8_t first, std::uint8_t last, std::uint32_t turn) {
    for (std::size_t index = first; index <= last; ++index) {
        Hls hls = rgb_to_hls(colours[index]);
        hls.hue = static_cast<std::int32_t>((static_cast<std::uint64_t>(hls.hue) + turn) % HUE_STEPS);
        colours[index] = hls_to_rgb(hls);
    }
}

void apply_hue_cycle(Palette& palette, const assets::PaletteRegistry& water, std::uint32_t turn) {
    Palette colours = bank_colours(water);
    rotate_hue(colours, water.first_index(), water.last_index(), turn);
    set_palette(palette, water, colours);
}

std::unique_ptr<BlendTables> build_blend_tables(const PaletteBanks& banks, RedWeight red_weight) {
    Palette colours{};

    for (const assets::PaletteRegistry* bank : {&banks.sprites, &banks.water, &banks.landscape}) {
        set_palette(colours, *bank, bank_colours(*bank));
    }

    std::unique_ptr<BlendTables> tables = blend_colours(colours, red_weight);
    constexpr assets::Rgb MASK_GREEN{.red = 0x1C, .green = 0x43, .blue = 0x23};
    const std::optional<assets::NearestColour> mask = banks.sprites.find_nearest(MASK_GREEN);
    tables->mask_row = mask ? mask->index : std::uint8_t{0};
    return tables;
}

std::unique_ptr<BlendTables> blend_colours(const Palette& colours, RedWeight red_weight) {
    constexpr std::int32_t NORMAL_RED_WEIGHT = 3;
    constexpr std::int32_t REDUCED_RED_WEIGHT = 1;
    auto tables = std::make_unique<BlendTables>();
    const std::int32_t linear_red_weight = red_weight == RedWeight::REDUCED ? REDUCED_RED_WEIGHT : NORMAL_RED_WEIGHT;

    // Both tables are symmetric: each pair is searched once.
    for (std::size_t first = 0; first < colours.size(); ++first) {
        for (std::size_t second = first; second < colours.size(); ++second) {
            const assets::Rgb& a = colours[first];
            const assets::Rgb& b = colours[second];
            const std::uint8_t additive = nearest(
                colours, {added_channel(a.red, b.red), added_channel(a.green, b.green), added_channel(a.blue, b.blue)},
                NORMAL_RED_WEIGHT);
            const std::uint8_t linear = nearest(
                colours,
                {linear_channel(a.red, b.red), linear_channel(a.green, b.green), linear_channel(a.blue, b.blue)},
                linear_red_weight);

            for (const std::size_t entry : {(second * colours.size()) + first, (first * colours.size()) + second}) {
                tables->additive[entry] = additive;
                tables->linear_light[entry] = linear;
            }
        }
    }

    return tables;
}

}  // namespace wh::renderer
