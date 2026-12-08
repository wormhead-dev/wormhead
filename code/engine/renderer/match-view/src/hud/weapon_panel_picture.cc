// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/weapon_panel_picture.hh>

#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/clipped.hh>

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <utility>

namespace wh::renderer::match_view {

namespace {

constexpr std::int32_t CELL = 29;            // a cell's pitch
constexpr std::int32_t LABEL_X = 6;
constexpr std::int32_t GRID_X = 33;
constexpr std::int32_t GRID_Y = 0;
constexpr std::int32_t ROW_TOP = 4;          // a row's cells and label below its line
constexpr std::int32_t ICON_SIZE = 24;
constexpr std::int32_t ICON_INSET = 4;       // the icon picture's part drawn, from (4, 4)
constexpr std::int32_t HATCH_FIRST = -1;     // a cell's hatch, around its icon
constexpr std::int32_t HATCH_LAST = 25;
constexpr std::int32_t LABEL_HATCH_LEFT = 3;  // the label's hatch, left of the grid
constexpr std::int32_t LABEL_HATCH_RIGHT = 29;
constexpr std::int32_t ALLIANCE_ROW = 16;
constexpr std::uint32_t MOST_TABS = 5;
constexpr std::int32_t TAB_LEFT = 5;          // an alliance's box in its tab
constexpr std::int32_t TAB_RIGHT = 27;
constexpr std::int32_t TAB_TOP = 18;          // from the picture's bottom
constexpr std::int32_t TAB_BOTTOM = 5;
constexpr std::int32_t TAB_INSET = 3;         // the boxes of the alliances not shown
constexpr std::int32_t TAB_FRAME_TOP = 20;    // a hovered tab's frame, from the bottom
constexpr std::int32_t TAB_FRAME_BOTTOM = 4;
constexpr std::int32_t TAB_FRAME_LEFT = 3;    // 29 * tab - 3 + 6
constexpr std::int32_t TAB_FRAME_RIGHT = 29;  // 29 * tab - 3 + 32
constexpr std::int32_t TAB_FRAME_FAR = 28;    // 29 * tab - 3 + 31
constexpr std::int32_t TABS_HEIGHT = 21;      // the alliances' row below the grid
constexpr std::int32_t TAB_LINES = 23;        // its two top lines, from the bottom
constexpr std::int32_t NAME_LINE_INSET = 3;
constexpr std::int32_t COUNT_INSET = 5;
constexpr std::int32_t LABEL_FONT = 8;
constexpr std::int32_t HOVERED_LABEL_FONT = 7;
constexpr std::int32_t NAME_FONT = 15;
constexpr std::int32_t DELAYED_NAME_FONT = 9;
constexpr std::int32_t RIGHT_ALIGNED = 0x20000;  // the font id's flag: drawn back from x

// The UI colours' entries.
enum class Colour : std::uint8_t {
    SUPER = 0,
    UTILITY = 1,
    GRID = 6,
    BACKDROP = 7,
    HOVERED = 8,
};
constexpr std::size_t FIXED_COLOURS = 9;

// Its fixed set, and Select Worm as the scheme says.
constexpr std::array SUPER_WEAPONS{ids::Weapon::EARTH_QUAKE, ids::Weapon::SUICIDE_BOMBER, ids::Weapon::POSTAL_STRIKE,
                                   ids::Weapon::MINE_STRIKE, ids::Weapon::MOLE_SQUADRON,  ids::Weapon::BRIDGEKIT,
                                   ids::Weapon::SCALES,      ids::Weapon::SUPER_BANANA,   ids::Weapon::SALLY_ARMY,
                                   ids::Weapon::MB_BOMB,     ids::Weapon::MING_VASE,      ids::Weapon::SHEEP_STRIKE,
                                   ids::Weapon::CARPET_BOMB, ids::Weapon::DONKEY,         ids::Weapon::NUCLEAR_BOMB,
                                   ids::Weapon::ARMAGEDDON,  ids::Weapon::FREEZE,         ids::Weapon::MAGIC_BULLET};

bool super_frame(ids::Weapon weapon, bool select_worm_super) {
    return weapon == ids::Weapon::SELECT_WORM ? select_worm_super : std::ranges::contains(SUPER_WEAPONS, weapon);
}

// A weapon's place in the icon and unusable tables, once kind_at has
// checked it is in both.
std::size_t index_of(ids::Weapon weapon) { return static_cast<std::size_t>(std::to_underlying(weapon)); }

// The Jet Pack through the Crate Shower.
bool super_utility(ids::Weapon weapon) {
    return weapon >= ids::Weapon::JET_PACK && weapon <= ids::Weapon::CRATE_SHOWER;
}

class Painter {
public:
    Painter(const WeaponPanelPictureScene& scene, const WeaponPanelLook& look, renderer::IndexedSurface& picture,
            TextDriver& text)
        : scene_(scene)
        , look_(look)
        , picture_(picture)
        , text_(text) {}

    std::expected<void, WeaponPanelError> draw() {
        if (const auto drawn = draw_grid(); !drawn) {
            return drawn;
        }

        // After the rebuild: the cell under the cursor framed and its weapon
        // named.
        if (scene_.hovered_column < 0 || scene_.hovered_row < 0) {
            return {};
        }

        if (const auto drawn = draw_cell(scene_.hovered_column, scene_.hovered_row, true); !drawn) {
            return drawn;
        }

        return draw_name_line(scene_.hovered_column, scene_.hovered_row);
    }

    std::expected<void, WeaponPanelError> draw_grid() {
        if (look_.colours.size() < FIXED_COLOURS) {
            return std::unexpected(WeaponPanelError::COLOUR_OUTSIDE);
        }

        const std::int32_t backdrop = colour(Colour::BACKDROP);
        const std::int32_t grid = colour(Colour::GRID);
        const std::int32_t width = scene_.width;
        const std::int32_t height = scene_.height;
        renderer::fill_rect_clipped(picture_, 0, 0, width, height, backdrop);
        picture_.put_pixel(0, 0, 0);
        picture_.put_pixel(width - 1, 0, 0);
        picture_.put_pixel(0, height - 1, 0);
        picture_.put_pixel(width - 1, height - 1, 0);

        if (scene_.multiple_alliances) {
            for (std::size_t tab = 0; tab < scene_.alliance_colours.size(); ++tab) {
                const auto at = static_cast<std::int32_t>(tab);
                const std::int32_t inset = scene_.shown_alliance != at ? TAB_INSET : 0;
                const auto fill = colour_number(scene_.alliance_colours[tab]);
                if (!fill) {
                    return std::unexpected(WeaponPanelError::COLOUR_OUTSIDE);
                }

                renderer::fill_rect_clipped(picture_, (CELL * at) + TAB_LEFT + inset, height - TAB_TOP + inset,
                                            (CELL * at) + TAB_RIGHT - inset, height - TAB_BOTTOM - inset, *fill);
            }
        }

        IndexShade carried = IndexShade::LIT;

        for (std::int32_t row = 0; row < scene_.row_count; ++row) {
            for (std::int32_t column = 0; column < scene_.column_count; ++column) {
                if (const auto drawn = draw_cell(column, row, false); !drawn) {
                    return drawn;
                }
            }

            const std::int32_t top = (CELL * row) + GRID_Y + ROW_TOP;
            if (const auto drawn = draw_label(row, top, LABEL_FONT, carried); !drawn) {
                return drawn;
            }
        }

        for (std::int32_t line = 0; line <= scene_.row_count; ++line) {
            renderer::fill_row_clipped(picture_, 1, width - 1, (CELL * line) + GRID_Y + 1, grid);
        }

        for (std::int32_t column = 0; column < scene_.column_count; ++column) {
            renderer::fill_column_clipped(picture_, (CELL * column) + GRID_X - 3, 1,
                                          (CELL * scene_.row_count) + GRID_Y + 2, grid);
        }

        for (const std::int32_t y : {0, 1, height - 2, height - 1}) {
            renderer::fill_row_clipped(picture_, 1, width - 1, y, grid);
        }

        for (const std::int32_t x : {0, 1, width - 2, width - 1}) {
            renderer::fill_column_clipped(picture_, x, 1, height - 1, grid);
        }

        picture_.put_pixel(2, 2, grid);
        picture_.put_pixel(width - 3, 2, grid);
        picture_.put_pixel(2, height - 3, grid);
        picture_.put_pixel(width - 3, height - 3, grid);

        if (scene_.multiple_alliances) {
            for (std::int32_t column = 0; column < scene_.column_count; ++column) {
                renderer::fill_column_clipped(picture_, (CELL * column) + GRID_X - 3, height - TABS_HEIGHT, height - 1,
                                              grid);
            }

            renderer::fill_row_clipped(picture_, 1, width - 1, height - TAB_LINES, grid);
            renderer::fill_row_clipped(picture_, 1, width - 1, height - TAB_LINES + 1, grid);
        }

        return {};
    }

    std::expected<void, WeaponPanelError> draw_cell_alone(PanelCellAt at, bool hovered) {
        if (look_.colours.size() < FIXED_COLOURS) {
            return std::unexpected(WeaponPanelError::COLOUR_OUTSIDE);
        }

        return draw_cell(at.column, at.row, hovered);
    }

    std::expected<void, WeaponPanelError> draw_name_line_alone(PanelCellAt at) {
        if (look_.colours.size() < FIXED_COLOURS) {
            return std::unexpected(WeaponPanelError::COLOUR_OUTSIDE);
        }

        return draw_name_line(at.column, at.row);
    }

private:
    // Within the table, which draw() checked.
    [[nodiscard]] std::int32_t colour(Colour entry) const { return look_.colours[static_cast<std::size_t>(entry)]; }

    [[nodiscard]] std::optional<std::int32_t> colour_number(std::int32_t number) const {
        if (number < 0 || static_cast<std::size_t>(number) >= look_.colours.size()) {
            return std::nullopt;
        }

        return look_.colours[static_cast<std::size_t>(number)];
    }

    // Every other pixel of a block, by the parity of its offsets.
    void hatch(std::int32_t left, std::int32_t top, std::int32_t first, std::int32_t last, std::int32_t colour) {
        for (std::int32_t across = first; across < last; ++across) {
            for (std::int32_t down = first; down < last; ++down) {
                if (((across ^ down) & 1) != 0) {
                    picture_.put_pixel(left + across, top + down, colour);
                }
            }
        }
    }

    // The label's strip, left of the grid: x from 3 to 28 against the row's
    // offsets from -1.
    void hatch_label_strip(std::int32_t top) {
        for (std::int32_t x = LABEL_HATCH_LEFT; x < LABEL_HATCH_RIGHT; ++x) {
            for (std::int32_t down = HATCH_FIRST; down < HATCH_LAST; ++down) {
                if (((x ^ down) & 1) != 0) {
                    picture_.put_pixel(x, top + down, look_.hatch);
                }
            }
        }
    }

    // A row's function-key label, greyed out where its pixels are black.
    std::expected<void, WeaponPanelError> draw_label(std::int32_t row, std::int32_t top, std::int32_t font,
                                                     IndexShade& carried) {
        if (!scene_.own_alliance) {
            hatch_label_strip(top);
        }

        if (static_cast<std::size_t>(row) >= scene_.row_groups.size()) {
            return std::unexpected(WeaponPanelError::GROUP_OUTSIDE);
        }

        const std::int32_t group = scene_.row_groups[static_cast<std::size_t>(row)];
        if (group < 0 || static_cast<std::size_t>(group) >= look_.group_labels.size()) {
            return std::unexpected(WeaponPanelError::GROUP_OUTSIDE);
        }

        const auto drawn =
            text_.draw_string(font, picture_, LABEL_X, top, look_.group_labels[static_cast<std::size_t>(group)]);
        if (!drawn) {
            return std::unexpected(WeaponPanelError::TEXT_NO_FONT);
        }

        if (scene_.own_alliance) {
            return {};
        }

        for (std::int32_t x = LABEL_X; x < LABEL_X + drawn->width; ++x) {
            for (std::int32_t down = 0; down < drawn->height; ++down) {
                if (((x ^ down) & 1) == 0) {
                    continue;
                }

                const IndexShade shade = look_.shades[picture_.at(x, top + down)];
                if (shade != IndexShade::NOT_HELD) {
                    carried = shade;
                }

                if (carried == IndexShade::BLACK) {
                    picture_.put_pixel(x, top + down, look_.hatch);
                }
            }
        }

        return {};
    }

    // A cell the counts and the cells both have (the cell's and the name line's
    // own bounds).
    [[nodiscard]] bool in_grid(std::int32_t column, std::int32_t row) const {
        return column >= 0 && row >= 0 && column < scene_.column_count && row < scene_.row_count &&
               static_cast<std::size_t>(row) < scene_.cells.size() &&
               static_cast<std::size_t>(column) < scene_.cells.front().size();
    }

    [[nodiscard]] std::expected<ids::Weapon, WeaponPanelError> kind_at(std::int32_t column, std::int32_t row) const {
        const ids::Weapon kind = scene_.cells[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)];
        const auto number = std::to_underlying(kind);
        if (number < 0 || static_cast<std::size_t>(number) >= look_.icons.size() ||
            static_cast<std::size_t>(number) >= scene_.unusable.size()) {
            return std::unexpected(WeaponPanelError::KIND_OUTSIDE);
        }

        return kind;
    }

    [[nodiscard]] std::int32_t frame_colour(ids::Weapon kind, bool hovered) const {
        if (!hovered) {
            return colour(Colour::BACKDROP);
        }

        if (kind == ids::Weapon::NONE || scene_.unusable[index_of(kind)]) {
            return colour(Colour::GRID);
        }

        if (super_frame(kind, look_.select_worm_super)) {
            return colour(Colour::SUPER);
        }

        if (super_utility(kind)) {
            return colour(Colour::UTILITY);
        }

        return colour(Colour::HOVERED);
    }

    // The cell's row 16: an alliance's tab framed, under the cursor when it is
    // an alliance's, else cleared (a rebuild draws no tab's frame); the tab's
    // number is compared unsigned, as WA.exe does.
    void draw_tab(std::int32_t tab, bool hovered) {
        if (static_cast<std::uint32_t>(tab) > MOST_TABS) {
            return;
        }

        const auto active = static_cast<std::int32_t>(scene_.alliance_colours.size());
        const std::int32_t frame = colour(hovered && tab < active ? Colour::HOVERED : Colour::BACKDROP);
        const std::int32_t left = (CELL * tab) + TAB_FRAME_LEFT;
        const std::int32_t top = scene_.height - TAB_FRAME_TOP;
        const std::int32_t bottom = scene_.height - TAB_FRAME_BOTTOM;
        renderer::fill_row_clipped(picture_, left, (CELL * tab) + TAB_FRAME_RIGHT, top, frame);
        renderer::fill_row_clipped(picture_, left, (CELL * tab) + TAB_FRAME_RIGHT, bottom, frame);
        renderer::fill_column_clipped(picture_, left, top, bottom, frame);
        renderer::fill_column_clipped(picture_, (CELL * tab) + TAB_FRAME_FAR, top, bottom, frame);
    }

    // A cell's frame, then its hatch, or its row's label and its icon.
    std::expected<void, WeaponPanelError> draw_cell(std::int32_t column, std::int32_t row, bool hovered) {
        if (scene_.multiple_alliances && row == ALLIANCE_ROW) {
            draw_tab(column, hovered);
            return {};
        }

        if (!in_grid(column, row)) {
            return {};
        }

        const auto kind = kind_at(column, row);
        if (!kind) {
            return std::unexpected(kind.error());
        }

        const std::int32_t frame = frame_colour(*kind, hovered);
        const std::int32_t left = GRID_X + (CELL * column);
        const std::int32_t top = (CELL * row) + GRID_Y + ROW_TOP;
        renderer::fill_row_clipped(picture_, left - 1, left + ICON_SIZE + 1, top - 1, frame);
        renderer::fill_row_clipped(picture_, left - 1, left + ICON_SIZE + 1, top + ICON_SIZE, frame);
        renderer::fill_column_clipped(picture_, left - 1, top - 1, top + ICON_SIZE, frame);
        renderer::fill_column_clipped(picture_, left + ICON_SIZE, top - 1, top + ICON_SIZE, frame);

        if (*kind == ids::Weapon::NONE) {
            if (!scene_.own_alliance) {
                hatch(left, top, HATCH_FIRST, HATCH_LAST, look_.hatch);
            }

            return {};
        }

        IndexShade carried = IndexShade::LIT;
        if (const auto drawn = draw_label(row, top, hovered ? HOVERED_LABEL_FONT : LABEL_FONT, carried); !drawn) {
            return drawn;
        }

        const WeaponIcons& icons = look_.icons[index_of(*kind)];
        if (!(hovered ? icons.hovered : icons.plain)) {
            return {};
        }

        const bool unusable = scene_.unusable[index_of(*kind)];
        const std::optional<renderer::ImageView>& icon = hovered && !unusable ? icons.hovered : icons.plain;
        if (!icon) {
            return std::unexpected(WeaponPanelError::NO_PLAIN_ICON);
        }

        if (!renderer::blit_rect(picture_, {.x = left,
                                            .y = top,
                                            .width = ICON_SIZE,
                                            .height = ICON_SIZE,
                                            .source = *icon,
                                            .source_x = ICON_INSET,
                                            .source_y = ICON_INSET})) {
            return std::unexpected(WeaponPanelError::ICON_OUTSIDE);
        }

        if (!scene_.own_alliance) {
            hatch(left, top, HATCH_FIRST, HATCH_LAST, look_.hatch);
        } else if (unusable) {
            hatch(left, top, 0, ICON_SIZE, colour(Colour::BACKDROP));
        }

        return {};
    }

    void hatch_name_line(std::int32_t top) {
        for (std::int32_t x = NAME_LINE_INSET; x < scene_.width - NAME_LINE_INSET; ++x) {
            for (std::int32_t down = 0; down < scene_.line_height; ++down) {
                if (((x ^ down) & 1) != 0) {
                    picture_.put_pixel(x, top + down, look_.hatch);
                }
            }
        }
    }

    // The line below the grid, cleared, and the hovered weapon's name (with its
    // delay, in another font) and its count on the right.
    std::expected<void, WeaponPanelError> draw_name_line(std::int32_t column, std::int32_t row) {
        const std::int32_t top =
            scene_.height - scene_.line_height - NAME_LINE_INSET - (scene_.multiple_alliances ? TABS_HEIGHT : 0);
        renderer::fill_rect_clipped(picture_, NAME_LINE_INSET, top, scene_.width - NAME_LINE_INSET,
                                    top + scene_.line_height, colour(Colour::BACKDROP));

        if (!scene_.name_line_open) {
            hatch_name_line(top);
        }

        if ((scene_.multiple_alliances && row == ALLIANCE_ROW) || !in_grid(column, row)) {
            return {};
        }

        if (scene_.cells[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)] == ids::Weapon::NONE) {
            return {};
        }

        std::int32_t font = NAME_FONT;
        std::string name(scene_.hovered_name);

        if (scene_.hovered_delay != 0) {
            font = DELAYED_NAME_FONT;

            if (scene_.hovered_delay > 0) {
                name = std::format("{}({})", scene_.hovered_name, scene_.hovered_delay);
            }
        }

        if (!text_.draw_string(font, picture_, LABEL_X, top, name)) {
            return std::unexpected(WeaponPanelError::TEXT_NO_FONT);
        }

        if (scene_.hovered_count > 0 && !text_.draw_string(font | RIGHT_ALIGNED, picture_, scene_.width - COUNT_INSET,
                                                           top, std::format("x{}", scene_.hovered_count))) {
            return std::unexpected(WeaponPanelError::TEXT_NO_FONT);
        }

        if (!scene_.own_alliance) {
            hatch_name_line(top);
        }

        return {};
    }

    const WeaponPanelPictureScene& scene_;
    const WeaponPanelLook& look_;
    renderer::IndexedSurface& picture_;
    TextDriver& text_;
};

}  // namespace

std::expected<void, WeaponPanelError> draw_weapon_panel_picture(const WeaponPanelPictureScene& scene,
                                                                const WeaponPanelLook& look,
                                                                renderer::IndexedSurface& picture, TextDriver& text) {
    return Painter(scene, look, picture, text).draw();
}

std::expected<void, WeaponPanelError> draw_weapon_panel_grid(const WeaponPanelPictureScene& scene,
                                                             const WeaponPanelLook& look,
                                                             renderer::IndexedSurface& picture, TextDriver& text) {
    return Painter(scene, look, picture, text).draw_grid();
}

std::expected<void, WeaponPanelError> draw_weapon_panel_cell(const WeaponPanelPictureScene& scene,
                                                             const WeaponPanelLook& look,
                                                             renderer::IndexedSurface& picture, TextDriver& text,
                                                             PanelCellAt at, bool hovered) {
    return Painter(scene, look, picture, text).draw_cell_alone(at, hovered);
}

std::expected<void, WeaponPanelError> draw_weapon_panel_name_line(const WeaponPanelPictureScene& scene,
                                                                  const WeaponPanelLook& look,
                                                                  renderer::IndexedSurface& picture, TextDriver& text,
                                                                  PanelCellAt at) {
    return Painter(scene, look, picture, text).draw_name_line_alone(at);
}

}  // namespace wh::renderer::match_view
