// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/art/loading_art.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/sprites/glyph_timings.hh>
#include <wh/math/fixed.hh>
#include <wh/renderer/art/palette_slots.hh>

#include <cstddef>
#include <utility>

namespace wh::renderer {

namespace {

// The warm-up bank spans every free index.
constexpr std::int32_t WARM_UP_COUNT = 254;
// The display's last colour, white from its mode's start; no bank takes its
// index, so a full bank's pixels (0xFF) show it.
constexpr std::size_t DISPLAY_WHITE_INDEX = 255;
constexpr assets::Rgb DISPLAY_WHITE{.red = 0xFF, .green = 0xFF, .blue = 0xFF};
// The colour the screen is cleared to.
constexpr std::int32_t CLEAR_COLOUR = 0;

}  // namespace

std::expected<void, SpriteLoadFailure> register_loading_icon(SpriteSet& sprites, const assets::DirArchive& gfx,
                                                             Palette& palette) {
    palette.at(DISPLAY_WHITE_INDEX) = DISPLAY_WHITE;
    // Fresh slots always have room for the warm-up bank.
    PaletteSlots warm_slots;
    auto warm_bank = create_bank(warm_slots, WARM_UP_COUNT).value();
    const auto registered = register_static_sprite(sprites, assets::CDROM_SPRITE, gfx, "cdrom.spr", warm_bank);
    if (!registered) {
        return std::unexpected(registered.error());
    }

    set_palette(palette, warm_bank, bank_colours(warm_bank));
    return {};
}

std::expected<LoadingArt, SpriteLoadFailure> build_loading_art(const assets::DirArchive& gfx) {
    LoadingArt art{.sprites = std::make_unique<SpriteSet>(), .palette = {}};
    if (auto registered = register_loading_icon(*art.sprites, gfx, art.palette); !registered) {
        return std::unexpected(registered.error());
    }

    return art;
}

std::array<driver::Call, 2> loading_screen_calls(std::int32_t width, std::int32_t height, std::int32_t phase) {
    // The clear runs from (-width, -height), past the display's top left
    // corner, to its bottom right; the display clips it.
    return {driver::FillRect{
                .left = -width, .top = -height, .right = width / 2, .bottom = height / 2, .colour = CLEAR_COLOUR},
            driver::DrawSprite{.x = math::Fixed::from_int(0),
                               .y = math::Fixed::from_int(-LOADING_ICON_RISE),
                               .sprite = assets::CDROM_SPRITE,
                               .phase = phase}};
}

}  // namespace wh::renderer
