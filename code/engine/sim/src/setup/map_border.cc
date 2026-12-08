// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/map_border.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim::setup {

namespace {

// The border strips are 8 pixels deep.
constexpr std::int32_t STRIP = 8;

// A pixel outside the mask is left out;
// bits are LSB first.
void set_solid(CollisionMask& mask, std::int32_t x, std::int32_t y) {
    if (x < 0 || x >= mask.width || y < 0 || y >= mask.height) {
        return;
    }

    const auto at = static_cast<std::size_t>(y) * mask.stride + static_cast<std::size_t>(x / 8);
    mask.rows[at] = static_cast<std::uint8_t>(mask.rows[at] | (1u << (x % 8)));
}

// A strip of whole columns, [first, first + strip), down the mask.
void fill_columns(CollisionMask& mask, std::int32_t first) {
    for (std::int32_t y = 0; y < mask.height; ++y) {
        for (std::int32_t x = first; x < first + STRIP; ++x) {
            set_solid(mask, x, y);
        }
    }
}

// A strip of whole rows, [first, first + strip), across the mask.
void fill_rows(CollisionMask& mask, std::int32_t first) {
    for (std::int32_t y = first; y < first + STRIP; ++y) {
        for (std::int32_t x = 0; x < mask.width; ++x) {
            set_solid(mask, x, y);
        }
    }
}

// Each edge's strip, and the clip edge it moves
//; the map border always asks for the top one. The picture
// is the art's size, which is the mask's.
void draw_border(Landscape& landscape, bool every_side) {
    CollisionMask& mask = landscape.mask;

    if (every_side) {
        landscape.clip_left = STRIP;
        fill_columns(mask, 0);
        landscape.clip_right = mask.width - STRIP;
        fill_columns(mask, mask.width - STRIP);
    }

    landscape.clip_top = STRIP;
    fill_rows(mask, 0);

    if (every_side) {
        landscape.clip_bottom = mask.height - STRIP;
        fill_rows(mask, mask.height - STRIP);
    }
}

}  // namespace

void apply_map_border(const SettingsBlock& settings, MatchSetup& setup, Landscape& landscape) {
    if (settings.indestructible_border != 0) {
        draw_border(landscape, true);
        setup.has_border = true;
    } else if (setup.has_border) {
        draw_border(landscape, false);
    }
}

}  // namespace wh::sim::setup
