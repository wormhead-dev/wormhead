// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's landscape art and its edits: the 8-bit art of the
// map, its collision and display masks (1 bit a pixel) and the soil the holes
// show (256 by 256), with, when teams recolour the land, a second art and soil.
// An edit lands a 1-bit mask on them to carve, rim or clear; an explosion's
// crater and a weapon's cut shape are such masks, and the rising water clears a
// row. The map's indestructible border is painted on once. Each edit reports
// the rectangle to redraw (the landscape's restore queue).
#pragma once

#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace wh::renderer::match_view {

// A picture of one bit a pixel: bit x % 8 of byte x / 8 of its row (lowest
// first), rows `stride` bytes apart. The bytes are the caller's.
struct BitPlane {
    std::span<std::uint8_t> bytes;
    std::int32_t stride = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;

    [[nodiscard]] bool at(std::int32_t x, std::int32_t y) const;
    void set(std::int32_t x, std::int32_t y, bool on) const;
};

// The same, to be read only: a mask an edit lands.
struct BitMask {
    std::span<const std::uint8_t> bytes;
    std::int32_t stride = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;

    [[nodiscard]] bool at(std::int32_t x, std::int32_t y) const;
};

// A 1-bit picture of its own, as the game makes one: rows of whole 32-bit
// words, all clear.
class BitPicture {
public:
    BitPicture(std::int32_t width, std::int32_t height);

    [[nodiscard]] BitPlane plane();
    [[nodiscard]] BitMask mask() const;

    [[nodiscard]] std::int32_t width() const { return width_; }

    [[nodiscard]] std::int32_t height() const { return height_; }

    // The game's filled circle on the 1-bit table: row k above and below the
    // centre, k below the radius, set or cleared over |dx| < floor(sqrt(r * r +
    // r - k * (k + 1))), clipped to the picture.
    void fill_circle(bool on, std::int32_t centre_x, std::int32_t centre_y, std::int32_t radius);

private:
    std::int32_t width_;
    std::int32_t height_;
    std::int32_t stride_;
    std::vector<std::uint8_t> bytes_;
};

// The soil's size: rows of 256, wrapped both ways.
inline constexpr std::size_t SOIL_BYTES = std::size_t{256} * 256;

struct LandArt {
    renderer::IndexedSurface* art = nullptr;
    BitPlane collision{};
    BitPlane display{};
    std::span<const std::uint8_t> soil{};
    // With team colours: the recoloured art and soil, edited alongside.
    renderer::IndexedSurface* layer_art = nullptr;
    std::span<const std::uint8_t> layer_soil{};
    std::int32_t rim = 0;        // the rim's colour
    std::int32_t layer_rim = 0;
    // The edits' clip: from its top left corner up to its far one, the art's
    // size or, past a border's strips, 8 less.
    std::int32_t clip_left = 0;
    std::int32_t clip_top = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    // Set, nothing is edited.
    bool frozen = false;
};

enum class LandEdit : std::uint8_t {
    CARVE,  // the art shows the soil where the display mask is set, else nothing; the land goes
    RIM,    // what is still land is painted the rim's colour
    CLEAR,  // the art and the display mask are cleared
};

struct LandRect {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;

    friend constexpr bool operator==(const LandRect&, const LandRect&) = default;
};

// A mask landed on the land: `mask` with its top left on (left, top), inside
// the clip. False when it misses the clip.
bool edit_land(LandArt& land, const BitMask& mask, std::int32_t left, std::int32_t top, LandEdit edit);

// Sixteen size classes, class k a picture of side 2 * (94k / 15 + 11) + 1
// holding a disc of radius 94k / 15 + 6 and, apart, the 5-pixel ring around it.
struct CraterStencils {
    static constexpr std::size_t CLASSES = 16;
    std::vector<BitPicture> discs;
    std::vector<BitPicture> rings;
};

[[nodiscard]] CraterStencils make_crater_stencils();

// The crater's switches: the logic version (below 6 a crater is at most the
// stencils' 100) and the pixel-bug emulation, which leaves out the background
// cleared inside a large crater.
struct CraterRules {
    std::int32_t logic_version = 0;
    bool keep_background = false;
};

// An explosion's crater of `radius` at (x, y). Up to 100 a stencil; from 75 the
// background inside 15 * radius / 130's stencil is cleared first. Past 100, a
// circle of its own up to 200, its background cleared to 10 * radius / 13.
// Nothing while frozen.
std::optional<LandRect> carve_crater(LandArt& land, const CraterStencils& stencils, std::int32_t radius, std::int32_t x,
                                     std::int32_t y, const CraterRules& rules);

// A weapon's cut shape: its exact mask, the one grown by its rim if it has one,
// its size with the rim and the hotspot that lands on the point.
struct LandShape {
    BitMask exact{};
    std::optional<BitMask> grown{};
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::int32_t hot_x = 0;
    std::int32_t hot_y = 0;
};

// The shape carved, its rim drawn.
LandRect cut_land(LandArt& land, const LandShape& shape, std::int32_t x, std::int32_t y);

// A picture landed on the land: `image` lands centred on (x, y): its pixels
// that are not 0 go into the art and set the collision mask, both clipped to
// the picture. `layer`, the recoloured art's own picture of it (for a girder),
// lands on the recoloured art when there is one, and sizes the rectangle
// redrawn. Even a frozen land takes it, and the display mask is left as it is.
// A picture whose rows run past its bytes is refused.
[[nodiscard]] std::expected<LandRect, renderer::BlitFault> land_image(LandArt& land, const renderer::ImageView& image,
                                                                      const std::optional<renderer::ImageView>& layer,
                                                                      std::int32_t x, std::int32_t y);

// The row at the water's new level clears from the art, the recoloured art and
// the collision mask.
LandRect flood_land_row(LandArt& land, std::int32_t water_level);

// WORMHEAD's zone closing a step: the columns from `left` up to but not
// including `right`, the clip's whole height, cut away from the art, the
// recoloured art and both masks, a frozen land's too. None when they miss the
// clip.
std::optional<LandRect> cut_land_columns(LandArt& land, std::int32_t left, std::int32_t right);

// The edges of the map the border paints. The match asks for all four when the
// map has an indestructible border (indestructible_border), and for the top
// alone when only land.dat has one.
struct BorderEdges {
    bool left = false;
    bool right = false;
    bool top = false;
    bool bottom = false;
};

// The stripes' two colours, in the art and in the recoloured art.
struct BorderColours {
    std::array<std::int32_t, 2> art{};
    std::array<std::int32_t, 2> layer{};
};

// An 8-pixel strip along each edge asked for, solid in the collision mask and,
// in both arts, diagonal stripes 8 pixels wide, (x, y) in colour ((x - y + 4)
// >> 3) & 1. Each edge moves its side of the edits' clip inside the strip. The
// whole art is the rectangle to restore.
LandRect draw_map_border(LandArt& land, const BorderEdges& edges, const BorderColours& colours);

}  // namespace wh::renderer::match_view
