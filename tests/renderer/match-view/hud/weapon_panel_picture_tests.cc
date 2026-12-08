// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's weapon panel picture: the grid's box, cells,
// labels, lines and border, a hovered cell's frame and icon, the alliances'
// tabs, and the name line; greyed out where the panel is not this machine's
// alliance's.
#include <wh/renderer/match_view/hud/weapon_panel_picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using wh::ids::Weapon;
using wh::renderer::ImageView;
using wh::renderer::IndexedSurface;
using wh::renderer::match_view::IndexShade;
using wh::renderer::match_view::TextDriver;
using wh::renderer::match_view::WeaponIcons;
using wh::renderer::match_view::WeaponPanelError;
using wh::renderer::match_view::WeaponPanelLook;
using wh::renderer::match_view::WeaponPanelPictureScene;

namespace {

constexpr std::int32_t SUPER_COLOUR = 40;
constexpr std::int32_t UTILITY_COLOUR = 41;
constexpr std::int32_t GRID_COLOUR = 46;
constexpr std::int32_t BACKDROP = 47;
constexpr std::int32_t HOVERED_COLOUR = 48;
constexpr std::int32_t HATCH = 99;
constexpr std::uint8_t BLACK_INK = 200;
constexpr std::uint8_t LIT_INK = 201;
constexpr std::uint8_t UNHELD_INK = 202;
constexpr std::int32_t LINE_HEIGHT = 10;
constexpr std::int32_t PANEL_WIDTH = 177;
constexpr std::int32_t PICTURE_WIDTH = 256;
constexpr std::int32_t PICTURE_HEIGHT = 480;
// Past WA.exe's 70, to reach the frames' last class.
constexpr std::int32_t KINDS = 80;
constexpr std::int32_t ICON_SIDE = 28;
constexpr std::size_t ICON_BYTES = 784;  // 28 by 28
constexpr std::uint8_t PLAIN_INK = 7;
constexpr std::uint8_t HOVERED_INK = 8;

constexpr std::array<std::int32_t, 9> COLOURS{SUPER_COLOUR, UTILITY_COLOUR, 42, 43, 44, 45, GRID_COLOUR,
                                              BACKDROP,     HOVERED_COLOUR};
constexpr std::array<std::string_view, 3> LABELS{"bn", "F1", "F2"};

struct Call {
    std::int32_t font = 0;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::string text;
    friend bool operator==(const Call&, const Call&) = default;
};

// A character is a column of two pixels: 'b' black, 'n' an index the bank
// does not hold, any other black over lit.
class TestText final : public TextDriver {
public:
    std::vector<Call> drawn;
    std::int32_t missing_font = -1;

    std::optional<TextDriver::Drawn> draw_string(std::int32_t font, IndexedSurface& surface, std::int32_t x,
                                                 std::int32_t y, std::string_view text) override {
        drawn.push_back({.font = font, .x = x, .y = y, .text = std::string(text)});

        if (font == missing_font) {
            return std::nullopt;
        }

        for (std::size_t at = 0; at < text.size(); ++at) {
            const char character = text[at];
            const auto column = x + static_cast<std::int32_t>(at);
            const std::uint8_t top = character == 'n' ? UNHELD_INK : BLACK_INK;
            const std::uint8_t bottom = character == 'n' ? UNHELD_INK : character == 'b' ? BLACK_INK : LIT_INK;
            surface.put_pixel(column, y, top);
            surface.put_pixel(column, y + 1, bottom);
        }

        return TextDriver::Drawn{.stopped_at = 0, .width = static_cast<std::int32_t>(text.size()), .height = 2};
    }

    std::optional<std::int32_t> char_advance(std::int32_t, std::uint8_t) override { return 1; }
};

struct Fixture {
    std::vector<std::uint8_t> plain = std::vector<std::uint8_t>(ICON_BYTES, PLAIN_INK);
    std::vector<std::uint8_t> hovered = std::vector<std::uint8_t>(ICON_BYTES, HOVERED_INK);
    std::vector<WeaponIcons> icons = std::vector<WeaponIcons>(KINDS);
    std::array<bool, KINDS> unusable{};
    std::array<std::array<Weapon, 5>, 2> cells{
        {{Weapon::BAZOOKA, Weapon::EARTH_QUAKE, Weapon::NONE, Weapon::JET_PACK, Weapon::SELECT_WORM},
         {Weapon::MORTAR, Weapon::NONE, Weapon::NONE, Weapon::NONE, Weapon::NONE}}};
    std::array<std::int32_t, 2> groups{1, 2};
    WeaponPanelLook look;
    WeaponPanelPictureScene scene;
    TestText text;
    IndexedSurface picture{PICTURE_WIDTH, PICTURE_HEIGHT};

    Fixture() {
        const ImageView plain_view{.width = ICON_SIDE, .height = ICON_SIDE, .stride = ICON_SIDE, .pixels = plain};
        const ImageView hovered_view{.width = ICON_SIDE, .height = ICON_SIDE, .stride = ICON_SIDE, .pixels = hovered};

        for (const std::size_t kind : {1U, 3U, 10U, 59U, 62U}) {
            icons[kind] = {.plain = plain_view, .hovered = hovered_view};
        }

        look.colours = COLOURS;
        look.hatch = HATCH;
        look.group_labels = LABELS;
        look.icons = icons;
        look.shades[BLACK_INK] = IndexShade::BLACK;
        look.shades[LIT_INK] = IndexShade::LIT;
        scene.width = PANEL_WIDTH;
        scene.height = LINE_HEIGHT + (29 * 2) + 6;
        scene.line_height = LINE_HEIGHT;
        scene.column_count = 5;
        scene.row_count = 2;
        scene.cells = cells;
        scene.row_groups = groups;
        scene.own_alliance = true;
        scene.unusable = unusable;
    }

    std::expected<void, WeaponPanelError> draw() {
        return wh::renderer::match_view::draw_weapon_panel_picture(scene, look, picture, text);
    }

    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const { return picture.at(x, y); }
};

}  // namespace

TEST_CASE("the panel is a box of cells with a border, its corners cleared", "[weapon-panel]") {
    Fixture panel;
    REQUIRE(panel.draw());
    const std::int32_t bottom = panel.scene.height - 1;
    // The corners, the double border and its inner corner pixels.
    CHECK(panel.at(0, 0) == 0);
    CHECK(panel.at(PANEL_WIDTH - 1, bottom) == 0);
    CHECK(panel.at(5, 0) == GRID_COLOUR);
    CHECK(panel.at(5, 1) == GRID_COLOUR);
    CHECK(panel.at(0, 40) == GRID_COLOUR);
    CHECK(panel.at(PANEL_WIDTH - 2, 40) == GRID_COLOUR);
    CHECK(panel.at(2, 2) == GRID_COLOUR);
    CHECK(panel.at(PANEL_WIDTH - 3, bottom - 2) == GRID_COLOUR);
    // The grid's lines: rows at 29r + 1, columns at 29c + 30 down to the grid's
    // end.
    CHECK(panel.at(100, 30) == GRID_COLOUR);
    CHECK(panel.at(100, 59) == GRID_COLOUR);
    CHECK(panel.at(30, 20) == GRID_COLOUR);
    CHECK(panel.at(30, 58) == GRID_COLOUR);
    CHECK(panel.at(30, 60) == BACKDROP);
    // The backdrop, an icon's middle from (4, 4) of its picture, an empty cell.
    CHECK(panel.at(20, 66) == BACKDROP);
    CHECK(panel.at(33, 4) == PLAIN_INK);
    CHECK(panel.at(56, 27) == PLAIN_INK);
    CHECK(panel.at(57, 4) == BACKDROP);
    CHECK(panel.at(91, 4) == BACKDROP);
    // A frame not hovered is the backdrop's colour.
    CHECK(panel.at(32, 10) == BACKDROP);
    // Each row's label at (6, 29r + 4) in font 8, drawn again by each of its
    // weapons' cells: "F1" for the first, "F2" for the second.
    const Call first{.font = 8, .x = 6, .y = 4, .text = "F1"};
    const Call second{.font = 8, .x = 6, .y = 33, .text = "F2"};
    CHECK(panel.text.drawn == std::vector<Call>{first, first, first, first, first, second, second});
    // Its own alliance's labels are not greyed out.
    CHECK(panel.at(7, 4) == BLACK_INK);
}

TEST_CASE("another alliance's panel is hatched, its labels' black pixels too", "[weapon-panel]") {
    Fixture panel;
    panel.scene.own_alliance = false;
    panel.groups = {0, 2};
    REQUIRE(panel.draw());
    // An empty cell: every other pixel from (-1, -1) to (24, 24) of it.
    CHECK(panel.at(90, 4) == HATCH);
    CHECK(panel.at(91, 4) == BACKDROP);
    CHECK(panel.at(91, 3) == HATCH);
    // An icon's cell likewise, over the icon.
    CHECK(panel.at(34, 4) == HATCH);
    CHECK(panel.at(33, 4) == PLAIN_INK);
    // The labels' strip: x 3 to 28 against the row's offsets.
    CHECK(panel.at(3, 4) == HATCH);
    CHECK(panel.at(4, 4) == BACKDROP);
    // "bn": the black pixel at (6, 5) hatched, then the unheld one at (7, 4)
    // hatched for the black read before it.
    CHECK(panel.at(6, 5) == HATCH);
    CHECK(panel.at(7, 4) == HATCH);
    CHECK(panel.at(6, 4) == BLACK_INK);
    // "F2": the lit pixel at (6, 34) is kept, the black one at (7, 33) hatched.
    CHECK(panel.at(6, 34) == LIT_INK);
    CHECK(panel.at(7, 33) == HATCH);
}

TEST_CASE("the hovered cell is framed by its weapon's class, and its label redrawn in font 7", "[weapon-panel]") {
    const auto frame_of = [](std::int32_t column, std::int32_t row, bool unusable_kind) {
        Fixture panel;
        panel.unusable[1] = unusable_kind;
        panel.scene.hovered_column = column;
        panel.scene.hovered_row = row;
        REQUIRE(panel.draw());
        return panel.at(32 + (29 * column), 10 + (29 * row));
    };
    CHECK(frame_of(0, 0, false) == HOVERED_COLOUR);
    CHECK(frame_of(0, 0, true) == GRID_COLOUR);
    CHECK(frame_of(1, 0, false) == SUPER_COLOUR);  // the Earthquake
    CHECK(frame_of(2, 0, false) == GRID_COLOUR);   // empty
    CHECK(frame_of(3, 0, false) == UTILITY_COLOUR);  // the Jet Pack
    CHECK(frame_of(4, 0, false) == HOVERED_COLOUR);  // Select Worm, the scheme says no
    Fixture past_utilities;
    past_utilities.cells[0][3] = static_cast<Weapon>(75);
    past_utilities.scene.hovered_column = 3;
    past_utilities.scene.hovered_row = 0;
    REQUIRE(past_utilities.draw());
    CHECK(past_utilities.at(119, 10) == HOVERED_COLOUR);
    Fixture super_59;
    super_59.look.select_worm_super = true;
    super_59.scene.hovered_column = 4;
    super_59.scene.hovered_row = 0;
    REQUIRE(super_59.draw());
    CHECK(super_59.at(148, 10) == SUPER_COLOUR);
    CHECK(super_59.text.drawn.at(7) == Call{.font = 7, .x = 6, .y = 4, .text = "F1"});
    // The hovered icon, and its weapon named on the line below the grid.
    CHECK(super_59.at(149, 4) == HOVERED_INK);
}

TEST_CASE("an unusable weapon keeps its plain icon, hatched in the backdrop's colour", "[weapon-panel]") {
    Fixture panel;
    panel.unusable[1] = true;
    panel.scene.hovered_column = 0;
    panel.scene.hovered_row = 0;
    REQUIRE(panel.draw());
    CHECK(panel.at(33, 4) == PLAIN_INK);
    CHECK(panel.at(34, 4) == BACKDROP);
    // Without its plain icon WA.exe would blit from nothing.
    Fixture missing;
    missing.unusable[1] = true;
    missing.icons[1].plain.reset();
    missing.scene.hovered_column = 0;
    missing.scene.hovered_row = 0;
    CHECK(missing.draw().error() == WeaponPanelError::NO_PLAIN_ICON);
    // A kind with no icon draws its label only.
    Fixture bare;
    bare.icons[1] = {};
    REQUIRE(bare.draw());
    CHECK(bare.at(33, 4) == BACKDROP);
}

TEST_CASE("the name line names the hovered weapon, its delay and its count", "[weapon-panel]") {
    const auto line_of = [](std::int32_t delay, std::int32_t count) {
        Fixture panel;
        panel.scene.hovered_column = 0;
        panel.scene.hovered_row = 0;
        panel.scene.hovered_name = "Bazooka";
        panel.scene.hovered_delay = delay;
        panel.scene.hovered_count = count;
        panel.scene.name_line_open = true;
        REQUIRE(panel.draw());
        return std::vector<Call>(panel.text.drawn.begin() + 8, panel.text.drawn.end());
    };
    const std::int32_t top = LINE_HEIGHT + (29 * 2) + 6 - LINE_HEIGHT - 3;
    CHECK(line_of(0, 0) == std::vector<Call>{{.font = 15, .x = 6, .y = top, .text = "Bazooka"}});
    CHECK(line_of(3, 2) == std::vector<Call>{{.font = 9, .x = 6, .y = top, .text = "Bazooka(3)"},
                                             {.font = 9 | 0x20000, .x = PANEL_WIDTH - 5, .y = top, .text = "x2"}});
    CHECK(line_of(-1, 0) == std::vector<Call>{{.font = 9, .x = 6, .y = top, .text = "Bazooka"}});
}

TEST_CASE("the name line is hatched when the team may not choose, and empty over an empty cell", "[weapon-panel]") {
    Fixture panel;
    panel.scene.hovered_column = 2;
    panel.scene.hovered_row = 0;
    REQUIRE(panel.draw());
    const std::int32_t top = panel.scene.height - LINE_HEIGHT - 3;
    CHECK(panel.text.drawn.size() == 7);
    CHECK(panel.at(3, top) == HATCH);
    CHECK(panel.at(4, top) == BACKDROP);
    // Another alliance's is hatched over its text too.
    Fixture other;
    other.scene.own_alliance = false;
    other.scene.name_line_open = true;
    other.scene.hovered_column = 0;
    other.scene.hovered_row = 0;
    other.scene.hovered_name = "zz";
    REQUIRE(other.draw());
    CHECK(other.at(7, top) == HATCH);
    // A cursor off the grid frames and names nothing.
    Fixture off;
    off.scene.hovered_column = 7;
    off.scene.hovered_row = 0;
    REQUIRE(off.draw());
    CHECK(off.text.drawn.size() == 7);
    off.scene.hovered_column = 0;
    off.scene.hovered_row = 5;
    REQUIRE(off.draw());
    CHECK(off.text.drawn.size() == 14);
    Fixture unset;
    unset.scene.hovered_column = 0;
    REQUIRE(unset.draw());
    CHECK(unset.text.drawn.size() == 7);
}

TEST_CASE("with more than one alliance each has a tab below the grid, the shown one larger", "[weapon-panel]") {
    const std::array<std::int32_t, 2> alliances{2, 3};
    Fixture panel;
    panel.scene.height += 21;
    panel.scene.multiple_alliances = true;
    panel.scene.alliance_colours = alliances;
    panel.scene.shown_alliance = 1;
    panel.scene.hovered_column = 1;
    panel.scene.hovered_row = 16;
    REQUIRE(panel.draw());
    const std::int32_t height = panel.scene.height;
    // The first tab's box, inset by 3; the shown one's whole.
    CHECK(panel.at(8, height - 15) == 42);
    CHECK(panel.at(7, height - 15) == BACKDROP);
    CHECK(panel.at(34, height - 18) == 43);
    // The tabs' lines and the hovered tab's frame.
    CHECK(panel.at(100, height - 23) == GRID_COLOUR);
    CHECK(panel.at(100, height - 22) == GRID_COLOUR);
    CHECK(panel.at(59, height - 10) == GRID_COLOUR);
    CHECK(panel.at(32, height - 20) == HOVERED_COLOUR);
    CHECK(panel.at(57, height - 10) == HOVERED_COLOUR);
    // The name line over the alliances' row is only cleared.
    CHECK(panel.text.drawn.size() == 7);
    // A weapon's cell: its name on the line above the tabs.
    panel.text.drawn.clear();
    panel.scene.hovered_column = 0;
    panel.scene.hovered_row = 0;
    REQUIRE(panel.draw());
    CHECK(panel.text.drawn.back().y == height - LINE_HEIGHT - 24);
    // A tab past the alliances is framed in the backdrop, one past the sixth
    // not at all.
    Fixture past;
    past.scene.multiple_alliances = true;
    past.scene.alliance_colours = alliances;
    past.scene.hovered_column = 3;
    past.scene.hovered_row = 16;
    REQUIRE(past.draw());
    CHECK(past.at(90, past.scene.height - 20) == BACKDROP);
    past.scene.hovered_column = 6;
    REQUIRE(past.draw());
}

TEST_CASE("each part alone, as WA.exe redraws the picture while the panel is used", "[weapon-panel]") {
    using wh::renderer::match_view::PanelCellAt;
    Fixture panel;
    panel.scene.hovered_column = 0;
    panel.scene.hovered_row = 0;
    // The grid alone frames no cell and names nothing.
    REQUIRE(wh::renderer::match_view::draw_weapon_panel_grid(panel.scene, panel.look, panel.picture, panel.text));
    CHECK(panel.at(32, 10) == BACKDROP);
    CHECK(panel.text.drawn.size() == 7);
    // A cell framed as under the cursor, then as left.
    REQUIRE(wh::renderer::match_view::draw_weapon_panel_cell(panel.scene, panel.look, panel.picture, panel.text,
                                                             {.column = 0, .row = 0}, true));
    CHECK(panel.at(32, 10) == HOVERED_COLOUR);
    REQUIRE(wh::renderer::match_view::draw_weapon_panel_cell(panel.scene, panel.look, panel.picture, panel.text,
                                                             {.column = 0, .row = 0}, false));
    CHECK(panel.at(32, 10) == BACKDROP);
    // No cell left of or above the grid.
    panel.text.drawn.clear();

    for (const PanelCellAt outside : {PanelCellAt{.column = -1, .row = 0}, PanelCellAt{.column = 0, .row = -1}}) {
        REQUIRE(wh::renderer::match_view::draw_weapon_panel_cell(panel.scene, panel.look, panel.picture, panel.text,
                                                                 outside, true));
        REQUIRE(wh::renderer::match_view::draw_weapon_panel_name_line(panel.scene, panel.look, panel.picture,
                                                                      panel.text, outside));
    }

    CHECK(panel.text.drawn.empty());
    // The name line for a cell, in font 15.
    panel.scene.hovered_name = "Bazooka";
    REQUIRE(wh::renderer::match_view::draw_weapon_panel_name_line(panel.scene, panel.look, panel.picture, panel.text,
                                                                  {.column = 0, .row = 0}));
    REQUIRE(panel.text.drawn.size() == 1);
    CHECK(panel.text.drawn.back().font == 15);
    CHECK(panel.text.drawn.back().text == "Bazooka");
    // An alliance's tab under the cursor, then left: its frame cleared.
    const std::array<std::int32_t, 2> alliances{2, 3};
    Fixture tabs;
    tabs.scene.height += 21;
    tabs.scene.multiple_alliances = true;
    tabs.scene.alliance_colours = alliances;
    REQUIRE(wh::renderer::match_view::draw_weapon_panel_grid(tabs.scene, tabs.look, tabs.picture, tabs.text));
    REQUIRE(wh::renderer::match_view::draw_weapon_panel_cell(tabs.scene, tabs.look, tabs.picture, tabs.text,
                                                             {.column = 1, .row = 16}, true));
    CHECK(tabs.at(32, tabs.scene.height - 20) == HOVERED_COLOUR);
    REQUIRE(wh::renderer::match_view::draw_weapon_panel_cell(tabs.scene, tabs.look, tabs.picture, tabs.text,
                                                             {.column = 1, .row = 16}, false));
    CHECK(tabs.at(32, tabs.scene.height - 20) == BACKDROP);
    // Too few colours: each part refuses.
    Fixture short_colours;
    short_colours.look.colours = std::span(COLOURS).first(8);
    CHECK(wh::renderer::match_view::draw_weapon_panel_grid(short_colours.scene, short_colours.look,
                                                           short_colours.picture, short_colours.text)
              .error() == WeaponPanelError::COLOUR_OUTSIDE);
    CHECK(wh::renderer::match_view::draw_weapon_panel_cell(short_colours.scene, short_colours.look,
                                                           short_colours.picture, short_colours.text,
                                                           {.column = 0, .row = 0}, true)
              .error() == WeaponPanelError::COLOUR_OUTSIDE);
    CHECK(wh::renderer::match_view::draw_weapon_panel_name_line(short_colours.scene, short_colours.look,
                                                                short_colours.picture, short_colours.text,
                                                                {.column = 0, .row = 0})
              .error() == WeaponPanelError::COLOUR_OUTSIDE);
}

TEST_CASE("what WA.exe would read past its tables is refused", "[weapon-panel]") {
    Fixture short_colours;
    short_colours.look.colours = std::span(COLOURS).first(8);
    CHECK(short_colours.draw().error() == WeaponPanelError::COLOUR_OUTSIDE);
    const std::array<std::int32_t, 1> far_colour{9};
    Fixture far_alliance;
    far_alliance.scene.multiple_alliances = true;
    far_alliance.scene.alliance_colours = far_colour;
    CHECK(far_alliance.draw().error() == WeaponPanelError::COLOUR_OUTSIDE);
    const std::array<std::int32_t, 1> negative_colour{-1};
    far_alliance.scene.alliance_colours = negative_colour;
    CHECK(far_alliance.draw().error() == WeaponPanelError::COLOUR_OUTSIDE);
    Fixture far_group;
    far_group.groups = {1, 3};
    CHECK(far_group.draw().error() == WeaponPanelError::GROUP_OUTSIDE);
    far_group.groups = {-1, 1};
    CHECK(far_group.draw().error() == WeaponPanelError::GROUP_OUTSIDE);
    Fixture empty_row;
    empty_row.cells[1] = {};
    empty_row.groups = {1, 3};
    CHECK(empty_row.draw().error() == WeaponPanelError::GROUP_OUTSIDE);
    Fixture few_groups;
    few_groups.scene.row_groups = std::span(few_groups.groups).first(1);
    CHECK(few_groups.draw().error() == WeaponPanelError::GROUP_OUTSIDE);
    Fixture far_kind;
    far_kind.cells[1][1] = static_cast<Weapon>(KINDS);
    CHECK(far_kind.draw().error() == WeaponPanelError::KIND_OUTSIDE);
    far_kind.cells[1][1] = static_cast<Weapon>(-1);
    CHECK(far_kind.draw().error() == WeaponPanelError::KIND_OUTSIDE);
    Fixture few_flags;
    few_flags.scene.unusable = std::span(few_flags.unusable).first(5);
    CHECK(few_flags.draw().error() == WeaponPanelError::KIND_OUTSIDE);
    const std::vector<std::uint8_t> tiny(100, PLAIN_INK);
    Fixture small_icon;
    small_icon.icons[3].plain = ImageView{.width = 10, .height = 10, .stride = 10, .pixels = tiny};
    CHECK(small_icon.draw().error() == WeaponPanelError::ICON_OUTSIDE);
}

TEST_CASE("a font the driver lacks is refused", "[weapon-panel]") {
    Fixture label;
    label.text.missing_font = 8;
    CHECK(label.draw().error() == WeaponPanelError::TEXT_NO_FONT);

    for (const std::int32_t font : {15, 9 | 0x20000}) {
        Fixture line;
        line.text.missing_font = font;
        line.scene.hovered_column = 0;
        line.scene.hovered_row = 0;
        line.scene.hovered_count = 4;
        line.scene.hovered_delay = font == 15 ? 0 : 1;
        CHECK(line.draw().error() == WeaponPanelError::TEXT_NO_FONT);
    }

    Fixture hovered_label;
    hovered_label.text.missing_font = 7;
    hovered_label.scene.hovered_column = 0;
    hovered_label.scene.hovered_row = 0;
    CHECK(hovered_label.draw().error() == WeaponPanelError::TEXT_NO_FONT);
}

TEST_CASE("a grid with fewer cells than its counts draws only what it has", "[weapon-panel]") {
    Fixture panel;
    panel.scene.cells = std::span(panel.cells).first(1);
    panel.scene.hovered_column = 0;
    panel.scene.hovered_row = 1;
    REQUIRE(panel.draw());
    CHECK(panel.at(33, 33) == BACKDROP);
    // Counted past the five a row has: nothing there either.
    Fixture wide;
    wide.scene.column_count = 6;
    wide.scene.hovered_column = 5;
    wide.scene.hovered_row = 0;
    REQUIRE(wide.draw());
    CHECK(wide.text.drawn.size() == 7);
}
