// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's weapon panel picture (256 by 480): what the game
// draws when the panel's grid is rebuilt, a frame around the cell under the
// cursor and the line below the grid naming its weapon (the panel's redraws).
// The grid, the cursor and which weapons may be chosen are wh-controls'
// WeaponPanel; the weapons' counts and delays the match's; the rest here is how
// it looks.
//
// The picture: a box in the backdrop colour with its corners cleared, a
// cell of 29 pixels for each weapon with the weapon's icon in it, each row
// labelled with its function key (or "Util"), grid lines and a double
// border; with more than one alliance, a tab for each below the grid in the
// alliance's colour. Where the panel is not this machine's own alliance's,
// a hatch of every other pixel greys it out.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/renderer/match_view/text/text_image.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>

namespace wh::renderer::match_view {

// What a palette index is in the sprites' bank (its registry's colours and
// used flags, the font driver's slot 5 for bank 1): the labels are greyed
// out where their pixels are black. An index the bank does not hold leaves
// the last answer standing, as WA.exe's loop keeps the colour it last read.
enum class IndexShade : std::uint8_t {
    NOT_HELD,
    BLACK,
    LIT,
};

// A weapon kind's two icon pictures: plain and under the cursor.
struct WeaponIcons {
    std::optional<renderer::ImageView> plain{};
    std::optional<renderer::ImageView> hovered{};
};

struct WeaponPanelLook {
    // The UI palette indices: the alliances' colours by number, and the frames'
    // (super weapons, utilities, the grid, the backdrop, the others).
    std::span<const std::int32_t> colours{};
    std::int32_t hatch = 0;  // the colour nearest (32, 32, 32)
    // Each function-key group's label, "Util" then "F1" to "F12".
    std::span<const std::string_view> group_labels{};
    // By weapon kind.
    std::span<const WeaponIcons> icons{};
    std::array<IndexShade, 256> shades{};
    // The scheme's answer for Select Worm's frame
    bool select_worm_super = false;
};

struct WeaponPanelPictureScene {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::int32_t line_height = 0;  // the name line's
    std::int32_t column_count = 0;
    std::int32_t row_count = 0;
    // Each row's five weapons, NONE for an empty cell.
    std::span<const std::array<ids::Weapon, 5>> cells{};
    std::span<const std::int32_t> row_groups{};
    // The alliances' tabs: shown with more than one, the shown one's index, and
    // each active alliance's colour number.
    bool multiple_alliances = false;
    std::int32_t shown_alliance = 0;
    std::span<const std::int32_t> alliance_colours{};
    // Not greyed out.
    bool own_alliance = false;
    // By weapon kind: the weapon cannot be chosen now.
    std::span<const bool> unusable{};
    // The cell under the cursor, -1 for none; row 16 is the alliances' row.
    std::int32_t hovered_column = -1;
    std::int32_t hovered_row = -1;
    // The name line: not greyed out while the panel's team may choose from the
    // alliance shown; the hovered weapon's name (the weapon table's), its delay
    // in turns (the alliance's) and its count, shown when above 0. For
    // draw_weapon_panel_name_line, the named cell's weapon's.
    bool name_line_open = false;
    std::string_view hovered_name{};
    std::int32_t hovered_delay = 0;
    std::int32_t hovered_count = 0;
};

enum class WeaponPanelError : std::uint8_t {
    // A font the text driver does not have: WA.exe goes on with the sizes
    // it last had.
    TEXT_NO_FONT,
    // A colour number past the UI table, a group past the labels or a kind
    // past the icons and flags: WA.exe reads whatever follows them.
    COLOUR_OUTSIDE,
    GROUP_OUTSIDE,
    KIND_OUTSIDE,
    // A hovered icon of an unusable weapon with no plain one: WA.exe blits
    // from a null picture.
    NO_PLAIN_ICON,
    // The icon's 24 by 24 from (4, 4) runs past it.
    ICON_OUTSIDE,
};

// The grid's drawing, then the cell and the name line for the cell under the
// cursor, into `picture` within its clip.
[[nodiscard]] std::expected<void, WeaponPanelError> draw_weapon_panel_picture(const WeaponPanelPictureScene& scene,
                                                                              const WeaponPanelLook& look,
                                                                              renderer::IndexedSurface& picture,
                                                                              TextDriver& text);

// Each part alone, as WA.exe redraws the picture while the panel is used
// (wh-controls' PanelRedraw): the grid with no cell under the cursor; the cell
// at (column, row), framed as under the cursor or not; and the name line for
// the cell at (column, row).
[[nodiscard]] std::expected<void, WeaponPanelError> draw_weapon_panel_grid(const WeaponPanelPictureScene& scene,
                                                                           const WeaponPanelLook& look,
                                                                           renderer::IndexedSurface& picture,
                                                                           TextDriver& text);

struct PanelCellAt {
    std::int32_t column = 0;
    std::int32_t row = 0;
};

[[nodiscard]] std::expected<void, WeaponPanelError> draw_weapon_panel_cell(const WeaponPanelPictureScene& scene,
                                                                           const WeaponPanelLook& look,
                                                                           renderer::IndexedSurface& picture,
                                                                           TextDriver& text, PanelCellAt cell,
                                                                           bool hovered);
[[nodiscard]] std::expected<void, WeaponPanelError> draw_weapon_panel_name_line(const WeaponPanelPictureScene& scene,
                                                                                const WeaponPanelLook& look,
                                                                                renderer::IndexedSurface& picture,
                                                                                TextDriver& text, PanelCellAt cell);

}  // namespace wh::renderer::match_view
