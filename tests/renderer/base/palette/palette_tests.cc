// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer palette: the palette's added colours, the fade's byte lerp, the
// order the frame fades the banks in, the hue cycle and the blend tables.
#include <wh/renderer/palette/palette.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>

using wh::assets::PaletteRegistry;
using wh::assets::Rgb;
using wh::renderer::FadeState;
using wh::renderer::Palette;
using wh::renderer::PaletteBanks;

namespace {

constexpr Rgb WHITE{255, 255, 255};
constexpr Rgb BLACK{};

// The match's banks: sprites 1..105, water 106..137, landscape 138..249.
struct Banks {
    PaletteRegistry sprites{1, 105};
    PaletteRegistry water{106, 137};
    PaletteRegistry landscape{138, 249};

    [[nodiscard]] PaletteBanks view() const { return {sprites, water, landscape}; }
};

void add(PaletteRegistry& bank, std::initializer_list<Rgb> colours) {
    for (const Rgb& colour : colours) {
        REQUIRE(bank.find_or_add(colour).has_value());
    }
}

Palette filled(Rgb colour) {
    Palette palette{};
    palette.fill(colour);
    return palette;
}

}  // namespace

TEST_CASE("setting a bank's palette copies only the colours the bank has added", "[palette]") {
    PaletteRegistry bank(10, 20);
    add(bank, {{1, 2, 3}, {4, 5, 6}});
    Palette palette = filled({9, 9, 9});
    wh::renderer::set_palette(palette, bank, wh::renderer::bank_colours(bank));
    CHECK(palette[9] == Rgb{9, 9, 9});
    CHECK(palette[10] == Rgb{1, 2, 3});
    CHECK(palette[11] == Rgb{4, 5, 6});
    CHECK(palette[12] == Rgb{9, 9, 9});

    // After a reset the bank's colours are still there to copy, but none is added.
    bank.reset();
    CHECK(wh::renderer::bank_colours(bank)[10] == Rgb{1, 2, 3});
    Palette untouched = filled({9, 9, 9});
    wh::renderer::set_palette(untouched, bank, wh::renderer::bank_colours(bank));
    CHECK(untouched == filled({9, 9, 9}));
}

TEST_CASE("a fade moves each byte by the product shifted down, rounding toward minus", "[palette]") {
    Palette colours = filled({10, 1, 200});
    wh::renderer::fade_toward(colours, 2, 3, 0x8000, BLACK);
    // -10 * 0x8000 >> 16 is -5; -1 * 0x8000 >> 16 is -1, so 1 goes to 0.
    CHECK(colours[2] == Rgb{5, 0, 100});
    CHECK(colours[3] == Rgb{5, 0, 100});
    CHECK(colours[1] == Rgb{10, 1, 200});
    CHECK(colours[4] == Rgb{10, 1, 200});

    Palette up = filled({10, 1, 200});
    wh::renderer::fade_toward(up, 0, 0, 0x8000, WHITE);
    CHECK(up[0] == Rgb{132, 128, 227});

    // Fractions are kept to 0..1.
    Palette none = filled({10, 1, 200});
    wh::renderer::fade_toward(none, 0, 255, -5, WHITE);
    CHECK(none == filled({10, 1, 200}));
    Palette whole = filled({10, 1, 200});
    wh::renderer::fade_toward(whole, 0, 255, 0x20000, WHITE);
    CHECK(whole == filled(WHITE));
}

TEST_CASE("the fade whitens and darkens each bank in WA.exe's order", "[palette]") {
    Banks banks;
    add(banks.sprites, {{100, 100, 100}});
    add(banks.water, {{100, 100, 100}});
    add(banks.landscape, {{100, 100, 100}});
    const Palette before = filled({7, 7, 7});

    Palette plain = before;
    wh::renderer::apply_fade(plain, banks.view(), FadeState{});
    CHECK(plain[1] == Rgb{100, 100, 100});
    CHECK(plain[106] == Rgb{100, 100, 100});
    CHECK(plain[138] == Rgb{100, 100, 100});
    CHECK(plain[2] == Rgb{7, 7, 7});

    // Half way to white by the screen flash, then half way to black: 177, 88.
    // The water bank first goes half way to white by its own flash: 177,
    // 216, 108.
    Palette faded = before;
    wh::renderer::apply_fade(faded, banks.view(),
                             FadeState{.to_black = 0x8000, .water_flash = 0x8000, .screen_flash = 0x8000});
    CHECK(faded[1] == Rgb{88, 88, 88});
    CHECK(faded[106] == Rgb{108, 108, 108});
    CHECK(faded[138] == Rgb{88, 88, 88});

    // The water flash is the water bank's alone.
    Palette water_only = before;
    wh::renderer::apply_fade(water_only, banks.view(), FadeState{.water_flash = 0x10000});
    CHECK(water_only[1] == Rgb{100, 100, 100});
    CHECK(water_only[106] == WHITE);
}

TEST_CASE("the hue cycle turns the water bank round the hue circle, and greys go black", "[palette]") {
    Banks banks;
    add(banks.water, {{255, 0, 0}, {128, 128, 128}});
    Palette palette{};
    wh::renderer::apply_hue_cycle(palette, banks.water, 80);
    CHECK(palette[106] == Rgb{0, 255, 0});
    CHECK(palette[107] == BLACK);

    // A whole turn gives the colours back as far as HLS keeps them: 128's
    // luminance 120 comes back as 127.
    Palette whole{};
    wh::renderer::apply_hue_cycle(whole, banks.water, 240);
    CHECK(whole[106] == Rgb{255, 0, 0});
    CHECK(whole[107] == Rgb{127, 127, 127});
}

TEST_CASE("the blend tables hold the nearest colour to two colours added", "[palette]") {
    const auto banks = std::make_unique<Banks>();
    add(banks->sprites, {{100, 0, 0}, {0, 100, 0}, {100, 100, 0}, {200, 0, 0}, {0, 80, 0}});
    const auto tables = wh::renderer::build_blend_tables(banks->view(), wh::renderer::RedWeight::NORMAL);
    const auto entry = [](std::size_t first, std::size_t second) { return (second * 256) + first; };
    CHECK(tables->additive[entry(1, 2)] == 3);
    CHECK(tables->additive[entry(2, 1)] == 3);
    CHECK(tables->additive[entry(1, 1)] == 4);
    // Black is the first index no bank added.
    CHECK(tables->additive[entry(0, 0)] == 6);
    // In linear light 100 and 0 make 73: (73, 73, 0) is nearest to (100, 100, 0).
    CHECK(tables->linear_light[entry(1, 2)] == 3);
    CHECK(tables->mask_row == 5);

    // With red weighing 1, (0, 80, 0) is nearer.
    const auto reduced = wh::renderer::build_blend_tables(banks->view(), wh::renderer::RedWeight::REDUCED);
    CHECK(reduced->linear_light[entry(1, 2)] == 5);
    CHECK(reduced->additive == tables->additive);

    // No sprite colours: the mask row is 0.
    const auto empty = std::make_unique<Banks>();
    CHECK(wh::renderer::build_blend_tables(empty->view(), wh::renderer::RedWeight::NORMAL)->mask_row == 0);
}
