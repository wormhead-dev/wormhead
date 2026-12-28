// SPDX-License-Identifier: GPL-3.0-or-later
// The weapon panel: the grid of the weapons an alliance has, opened with the
// pointer's second button, moved over with the pointer and picked from with its
// first (driven on message PRODUCE_INPUT and every displayed frame, refreshed as WA.exe
// refreshes it). It is this machine's, outside the sync stream; a weapon picked
// becomes command 51.
//
// The grid has a row for each function-key group the alliance has a weapon
// in, five weapons a row in kind order, and below them a row of alliances
// when this machine's player sees more than one. Positions are in the panel's
// own pixels, 16.16 where WA.exe keeps them so; the panel's look (where it is
// on screen, its slide, its highlight) is the front end's.
#pragma once

#include <wh/controls/focus/focus_handle.hh>
#include <wh/controls/focus/focus_stack.hh>
#include <wh/sim/state/match_state.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

namespace wh::controls {

struct WeaponGrid {
    static constexpr std::int32_t COLUMNS = 5;
    static constexpr std::size_t MAX_ROWS = 13;

    // Five once built, and the rows that have a weapon.
    std::int32_t column_count = 0;
    std::int32_t row_count = 0;
    // The weapon kinds, NONE for an empty cell.
    std::array<std::array<sim::Weapon, COLUMNS>, MAX_ROWS> cells{};
    // Each row's function-key group.
    std::array<std::int32_t, MAX_ROWS> row_groups{};

    friend bool operator==(const WeaponGrid&, const WeaponGrid&) = default;
};

// A cell of the grid, or of the alliances' row (row 16).
struct PanelCell {
    std::int32_t column = 0;
    std::int32_t row = 0;
    friend bool operator==(const PanelCell&, const PanelCell&) = default;
};

// What WA.exe redraws of the panel's picture as the panel is used, for the
// front end to draw in the same order: the whole grid, a cell framed as under
// the cursor or not, and the line naming a cell's weapon.
struct GridRedrawn {
    friend bool operator==(const GridRedrawn&, const GridRedrawn&) = default;
};

struct CellRedrawn {
    PanelCell cell{};
    bool hovered = false;
    friend bool operator==(const CellRedrawn&, const CellRedrawn&) = default;
};

struct NameLineRedrawn {
    PanelCell cell{};
    friend bool operator==(const NameLineRedrawn&, const NameLineRedrawn&) = default;
};

using PanelRedraw = std::variant<GridRedrawn, CellRedrawn, NameLineRedrawn>;

// What the panel tells the front end to play as it is used.
enum class PanelCue : std::uint8_t {
    NONE,
    TAKEN,    // sound 119: a weapon or an alliance picked
    REFUSED,  // sound 120: nothing to pick there, or nothing to open
};

class WeaponPanel {
public:
    static constexpr std::int32_t ALLIANCE_ROW = 16;
    static constexpr std::int32_t CELL_SIZE = 29;
    static constexpr std::size_t MAX_ALLIANCES = 6;

    // The alliances this machine's player sees, every one while it plays a
    // recording (`playback`). `line_height` is the panel font's (font 15's
    // space), which the panel's height counts.
    void start(const sim::MatchState& match, std::int32_t player, bool playback, std::int32_t line_height);

    [[nodiscard]] bool open() const { return open_; }

    [[nodiscard]] std::int32_t team() const { return team_; }

    [[nodiscard]] std::int32_t alliance_index() const { return alliance_index_; }

    [[nodiscard]] std::int32_t alliance() const;
    [[nodiscard]] std::int32_t count(const sim::MatchState& match, std::size_t weapon) const;

    [[nodiscard]] std::int32_t active_count() const { return active_count_; }

    [[nodiscard]] std::int32_t active_alliance(std::int32_t index) const;

    [[nodiscard]] bool multiple_alliances() const { return multiple_alliances_; }

    [[nodiscard]] const WeaponGrid& grid() const { return grid_; }

    [[nodiscard]] std::int32_t width() const { return width_; }

    [[nodiscard]] std::int32_t height() const { return height_; }

    [[nodiscard]] std::int32_t cursor_x() const { return cursor_x_; }

    [[nodiscard]] std::int32_t cursor_y() const { return cursor_y_; }

    [[nodiscard]] PanelCell hovered_cell() const { return hovered_cell_; }

    [[nodiscard]] sim::Weapon hovered_weapon() const { return hovered_weapon_; }

    [[nodiscard]] bool may_choose() const { return may_choose_; }

    [[nodiscard]] bool stale() const { return stale_; }

    [[nodiscard]] std::int32_t slide() const { return slide_; }

    [[nodiscard]] std::int32_t slide_target() const { return slide_target_; }

    [[nodiscard]] FocusHandle place() const { return place_; }

    // The picture's redraws since the last take, in order; a grid redrawn
    // drops the ones before it, which it draws over.
    [[nodiscard]] std::vector<PanelRedraw> take_redraws() { return std::exchange(redraws_, {}); }

    // The cell under a pixel of the panel, the alliances' row below the grid
    // when there is one.
    [[nodiscard]] PanelCell cell_at(std::int32_t x, std::int32_t y) const;
    // A cell's middle, 16.16.
    [[nodiscard]] std::array<std::int32_t, 2> cell_center(PanelCell cell) const;
    // The alliance under the cursor's row: its index, -1 past the last, -2 off
    // the row.
    [[nodiscard]] std::int32_t alliance_under_cursor() const;

    // The weapon under the cursor, its group and column; NONE and 0 off the
    // grid.
    struct Hovered {
        sim::Weapon weapon = sim::Weapon::NONE;
        std::int32_t group = 0;
        std::int32_t column = 0;
        friend bool operator==(const Hovered&, const Hovered&) = default;
    };

    [[nodiscard]] Hovered hovered() const;
    // Its team may choose, from its own alliance's weapons.
    [[nodiscard]] bool matches_own_alliance(const sim::MatchState& match) const;
    // The weapon under the cursor cannot be chosen.
    [[nodiscard]] bool unusable(const sim::MatchState& match, sim::Weapon weapon) const;

    // The team the panel is for (0 for none), and its alliance as the one
    // shown.
    void set_team(const sim::MatchState& match, std::int32_t team);

    void clear_team() { team_ = 0; }

    // The alliance shown, by its group: a spectator's turn's team's.
    void show_alliance(std::int32_t alliance) { alliance_index_ = alliance; }

    // Picked from the alliances' row.
    void choose_alliance(std::int32_t index);
    // Worked out each displayed frame by its team (on message DISPLAY_FRAME).
    void set_may_choose(bool may_choose, bool has_display);

    void mark_stale() { stale_ = true; }

    // Open, with the pointer's place at 4.
    void open_panel(FocusStack& pointer_stack);
    // Closed, its place given up.
    void close(FocusStack& pointer_stack);
    // The pointer's motion, 16.16, waiting for the next move.
    void push_motion(std::int32_t dx, std::int32_t dy);
    // The waiting motion moves the cursor.
    void apply_motion();
    // The cursor, kept on the panel, and the cell under it.
    void move_cursor(std::int32_t x, std::int32_t y);

    // A front end's own panel, which WA.exe has no counterpart of: the
    // cursor put on a cell's middle (an alliance's on the alliances' row),
    // and the weapon there found at once.
    void point_at(PanelCell cell);
    // The cursor a cell over along the filled cells (the alliances' row
    // below the last row), from the first cell when it is on none; held at
    // the ends.
    void step(std::int32_t columns, std::int32_t rows);

    // The cell pointed at picked at the panel's next turn, as the pointer's
    // first button would (process_panel); taken once. Asked while the panel
    // is shut, or before it opens or shuts, it is dropped.
    void ask_pick() { pick_asked_ = true; }

    [[nodiscard]] bool take_pick() { return std::exchange(pick_asked_, false); }

    // The panel shut at its next turn, as the pointer's second button would:
    // a click off a front end's own panel. Taken and dropped as ask_pick.
    void ask_close() { close_asked_ = true; }

    [[nodiscard]] bool take_close() { return std::exchange(close_asked_, false); }

    // The grid and the cursor's place: rebuilt from the alliance's weapons, the
    // cursor kept on the weapon it was on, or its row.
    void rebuild(const sim::MatchState& match, std::int32_t player, bool playback);
    // The slide eased by `step`; while open the grid rebuilt if stale, the
    // weapon under the cursor found, and the waiting motion moved.
    void update(const sim::MatchState& match, std::int32_t player, bool playback, std::int32_t step);

    friend bool operator==(const WeaponPanel&, const WeaponPanel&) = default;

private:
    std::int32_t alliance_index_ = 0;
    std::array<std::int32_t, MAX_ALLIANCES> active_{};
    std::int32_t active_count_ = 0;
    std::int32_t pending_x_ = 0;
    std::int32_t pending_y_ = 0;
    std::int32_t width_ = 0;
    std::int32_t height_ = 0;
    PanelCell hovered_cell_{.column = -1, .row = -1};
    std::int32_t cursor_x_ = 0;
    std::int32_t cursor_y_ = 0;
    std::int32_t grid_x_ = 0;
    std::int32_t grid_y_ = 0;
    std::int32_t line_height_ = 0;
    WeaponGrid grid_;
    FocusHandle place_;
    sim::Weapon hovered_weapon_ = sim::Weapon::NONE;
    bool multiple_alliances_ = false;
    std::int32_t team_ = 0;
    bool stale_ = false;
    bool may_choose_ = false;
    std::int32_t slide_ = 0;
    std::int32_t slide_target_ = 0;
    bool open_ = false;
    std::vector<PanelRedraw> redraws_;
    bool pick_asked_ = false;
    bool close_asked_ = false;
};

}  // namespace wh::controls
