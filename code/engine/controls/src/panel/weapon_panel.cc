// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/panel/weapon_panel.hh>

#include <commands/match_view.hh>
#include <commands/pixels.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/state/round_gate.hh>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdlib>
#include <utility>

namespace wh::controls {

namespace {

// The grid's place in the panel and the alliances' row's height.
constexpr std::int32_t GRID_LEFT = 33;
constexpr std::int32_t GRID_TOP = 0;
constexpr std::int32_t GRID_WIDTH = 144;
constexpr std::int32_t ALLIANCE_ROW_HEIGHT = 23;
// The panel's drawing buffer, which bounds it: 256 by 480.
constexpr std::int32_t BUFFER_WIDTH = 256;
constexpr std::int32_t BUFFER_HEIGHT = 480;
constexpr std::int32_t FIRST_KIND = 1;
constexpr std::int32_t LAST_KIND = 70;
// The stock's retreat and sudden-death amounts, kinds 67..70.
constexpr std::int32_t FIRST_AMOUNT = 67;

[[nodiscard]] std::int32_t high(std::int32_t fixed) { return fixed >> 16; }

// `value` held within 0..count - 1 the way WA.exe does: an unsigned test,
// then the sign picks the end.
[[nodiscard]] std::int32_t bounded(std::int32_t value, std::int32_t count) {
    if (std::bit_cast<std::uint32_t>(value) > std::bit_cast<std::uint32_t>(count - 1)) {
        return value < 0 ? 0 : count - 1;
    }

    return value;
}

}  // namespace

void WeaponPanel::start(const sim::MatchState& match, std::int32_t player, bool playback, std::int32_t line_height) {
    *this = WeaponPanel{};
    line_height_ = line_height;
    stale_ = true;
    const sim::Settings& settings = match.settings;
    std::array<bool, MAX_ALLIANCES> shown{};
    const auto alliances = std::min<std::int32_t>(settings.alliance_count, static_cast<std::int32_t>(MAX_ALLIANCES));

    if (playback) {
        active_count_ = alliances;

        for (std::int32_t index = 0; index < alliances; ++index) {
            active_[static_cast<std::size_t>(index)] = index;
        }

        alliance_index_ = 0;
        multiple_alliances_ = active_count_ > 1;
        return;
    }

    alliance_index_ = -1;
    const std::size_t teams = std::min<std::size_t>(settings.team_count, settings.roster.size());
    for (std::size_t index = 0; index < teams; ++index) {
        if (settings.roster[index].player == player) {
            alliance_index_ = 0;
            const auto alliance = static_cast<std::size_t>(settings.roster[index].alliance);
            if (alliance < MAX_ALLIANCES) {
                shown[alliance] = true;
            }
        }
    }

    for (std::int32_t alliance = 0; alliance < alliances; ++alliance) {
        if (shown[static_cast<std::size_t>(alliance)]) {
            active_[static_cast<std::size_t>(active_count_++)] = alliance;
        }
    }

    multiple_alliances_ = settings.rules().panel_shows_every_alliance() && active_count_ > 1;
}

std::int32_t WeaponPanel::alliance() const { return active_alliance(alliance_index_); }

std::int32_t WeaponPanel::count(const sim::MatchState& match, std::size_t weapon) const {
    const std::int32_t shown = alliance();
    if (team_ > 0 && match.settings.roster[static_cast<std::size_t>(team_ - 1)].alliance == shown) {
        const auto& share = match.round_gate.shares.at(static_cast<std::size_t>(team_ - 1));
        if (share) {
            return share->at(weapon);
        }
    }

    // Shown for no team of its own, an alliance has all its teams hold.
    return sim::alliance_stock(match, static_cast<std::size_t>(shown)).at(weapon);
}

std::int32_t WeaponPanel::active_alliance(std::int32_t index) const {
    return index >= 0 && index < static_cast<std::int32_t>(MAX_ALLIANCES) ? active_[static_cast<std::size_t>(index)]
                                                                          : -1;
}

PanelCell WeaponPanel::cell_at(std::int32_t x, std::int32_t y) const {
    if (multiple_alliances_ && y >= height_ - ALLIANCE_ROW_HEIGHT) {
        std::int32_t column = (x - grid_x_ + 32) / CELL_SIZE;
        if (std::bit_cast<std::uint32_t>(column) > 5U) {
            column = column < 0 ? 0 : 5;
        }

        return {.column = column, .row = ALLIANCE_ROW};
    }

    const std::int32_t column = (x - grid_x_ + 2) / CELL_SIZE;
    const std::int32_t row = (y - grid_y_ - 3) / CELL_SIZE;
    return {.column = bounded(column, grid_.column_count), .row = bounded(row, grid_.row_count)};
}

std::array<std::int32_t, 2> WeaponPanel::cell_center(PanelCell cell) const {
    const std::int32_t column = bounded(cell.column, grid_.column_count);
    const std::int32_t row = bounded(cell.row, grid_.row_count);
    return {to_fixed(grid_x_ + CELL_SIZE * column + 18), to_fixed(grid_y_ + CELL_SIZE * row + 25)};
}

std::int32_t WeaponPanel::alliance_under_cursor() const {
    if (grid_.column_count <= 0 || grid_.row_count <= 0) {
        return -2;
    }

    const PanelCell cell = cell_at(high(cursor_x_), high(cursor_y_));
    if (!multiple_alliances_ || cell.row != ALLIANCE_ROW) {
        return -2;
    }

    return cell.column >= active_count_ ? -1 : cell.column;
}

WeaponPanel::Hovered WeaponPanel::hovered() const {
    if (grid_.column_count <= 0 || grid_.row_count <= 0) {
        return {};
    }

    const PanelCell cell = cell_at(high(cursor_x_), high(cursor_y_));
    if (multiple_alliances_ && cell.row == ALLIANCE_ROW) {
        return {};
    }

    const auto row = static_cast<std::size_t>(cell.row);
    return {.weapon = grid_.cells[row][static_cast<std::size_t>(cell.column)],
            .group = grid_.row_groups[row],
            .column = cell.column};
}

bool WeaponPanel::matches_own_alliance(const sim::MatchState& match) const {
    if (!may_choose_ || team_ == 0) {
        return false;
    }

    return alliance() == match.settings.roster[static_cast<std::size_t>(team_ - 1)].alliance;
}

bool WeaponPanel::unusable(const sim::MatchState& match, sim::Weapon weapon) const {
    const std::size_t kind = ids::weapon_index(weapon);

    // The kinds end at 70, the last of the amounts.
    if (match.data.teams.inventories[static_cast<std::size_t>(alliance())].flags[kind] != 0 ||
        std::to_underlying(weapon) >= FIRST_AMOUNT) {
        return true;
    }

    if (team_ == 0) {
        return false;
    }

    if (weapon == sim::Weapon::SELECT_WORM && !has_two_living_worms(match, team_)) {
        return true;
    }

    const sim::WeaponDef& definition = match.setup.weapons[kind];
    const sim::TeamRecord& record = match.data.teams.teams[static_cast<std::size_t>(team_ - 1)];

    // A utility already in use, by its bit in the team's flags.
    if (definition.aim_style == sim::AimStyle::IN_PLACE &&
        definition.type == std::to_underlying(sim::InPlaceType::UTILITY) &&
        !match.settings.rules().tools_not_refused_by_bits() &&
        ((1U << static_cast<std::uint32_t>(definition.parameter)) & record.flags) != 0) {
        return true;
    }

    if (weapon != sim::Weapon::TELEPORT) {
        const std::uint32_t worm = record.active_worm;
        if (worm == 0 || record.worms[worm - 1].control_state == sim::WormState::AWAITING_SPAWN) {
            return true;
        }
    }

    return false;
}

void WeaponPanel::set_team(const sim::MatchState& match, std::int32_t team) {
    if (team_ != team && sim::rounds_gated(match)) {
        stale_ = true;
    }
    team_ = team;

    if (team == 0) {
        return;
    }

    const std::int32_t alliance = match.settings.roster[static_cast<std::size_t>(team - 1)].alliance;

    for (std::int32_t index = 0; index < active_count_; ++index) {
        if (active_[static_cast<std::size_t>(index)] == alliance) {
            if (index != alliance_index_) {
                alliance_index_ = index;
                stale_ = true;
            }

            return;
        }
    }
}

void WeaponPanel::choose_alliance(std::int32_t index) {
    alliance_index_ = index;
    stale_ = true;
}

void WeaponPanel::set_may_choose(bool may_choose, bool has_display) {
    if (may_choose_ == may_choose) {
        return;
    }

    may_choose_ = may_choose;

    if (has_display) {
        stale_ = true;
    }
}

void WeaponPanel::open_panel(FocusStack& pointer_stack) {
    open_ = true;
    pick_asked_ = false;
    close_asked_ = false;

    if (!place_.held()) {
        place_ = pointer_stack.acquire(PANEL_PRIORITY);
    }

    slide_target_ = math::Fixed::ONE_RAW;
}

void WeaponPanel::close(FocusStack& pointer_stack) {
    open_ = false;
    pick_asked_ = false;
    close_asked_ = false;
    pointer_stack.release(place_);
    slide_target_ = 0;
}

void WeaponPanel::push_motion(std::int32_t dx, std::int32_t dy) {
    if (dx != 0) {
        pending_x_ = dx;
    }

    if (dy != 0) {
        pending_y_ = dy;
    }
}

// The motion added to the cursor, wrapping as WA.exe's add does. WA.exe also
// eases the cursor toward a cell's middle by two amounts that stay zero, so
// that part never runs and is left out.
void WeaponPanel::apply_motion() {
    if (pending_x_ == 0 && pending_y_ == 0) {
        return;
    }

    move_cursor(math::wrapping_add(cursor_x_, pending_x_), math::wrapping_add(cursor_y_, pending_y_));
    pending_y_ = 0;
    pending_x_ = 0;
}

// A new cell under the cursor redraws the one it left, then frames itself and
// names its weapon.
void WeaponPanel::move_cursor(std::int32_t x, std::int32_t y) {
    const std::int32_t right = to_fixed(width_);
    const std::int32_t bottom = to_fixed(height_);
    cursor_x_ = x < 0 ? 0 : (x <= right ? x : right);
    cursor_y_ = y < 0 ? 0 : (y <= bottom ? y : bottom);
    const PanelCell cell = cell_at(high(cursor_x_), high(cursor_y_));
    if (cell == hovered_cell_) {
        return;
    }

    // WA.exe asks that the cell left has a column and a row; it has both or
    // neither (none since the rebuild).
    if (hovered_cell_.row >= 0) {
        redraws_.emplace_back(CellRedrawn{.cell = hovered_cell_, .hovered = false});
    }

    // WA.exe also asks that the new cell is not negative, which cell_at
    // never gives on the cursor's pixels.
    redraws_.emplace_back(CellRedrawn{.cell = cell, .hovered = true});
    redraws_.emplace_back(NameLineRedrawn{.cell = cell});
    hovered_cell_ = cell;
}

void WeaponPanel::point_at(PanelCell cell) {
    if (multiple_alliances_ && cell.row == ALLIANCE_ROW) {
        // The alliances' cells start 32 pixels left of the grid (cell_at).
        const std::int32_t x = grid_x_ - 32 + (CELL_SIZE * cell.column) + (CELL_SIZE / 2);
        move_cursor(to_fixed(x), to_fixed(height_ - (ALLIANCE_ROW_HEIGHT / 2)));
    } else {
        const auto middle = cell_center(cell);
        move_cursor(middle[0], middle[1]);
    }

    hovered_weapon_ = hovered().weapon;
}

void WeaponPanel::step(std::int32_t columns, std::int32_t rows) {
    // The rows the cursor goes through, and the cells filled in each.
    std::vector<std::int32_t> order;
    order.reserve(static_cast<std::size_t>(grid_.row_count) + 1);

    for (std::int32_t row = 0; row < grid_.row_count; ++row) {
        order.push_back(row);
    }

    if (multiple_alliances_) {
        order.push_back(ALLIANCE_ROW);
    }

    const auto filled = [this](std::int32_t row) {
        if (row == ALLIANCE_ROW) {
            return active_count_;
        }

        const auto& cells = grid_.cells[static_cast<std::size_t>(row)];
        return static_cast<std::int32_t>(
            std::ranges::count_if(cells, [](sim::Weapon kind) { return kind != sim::Weapon::NONE; }));
    };

    if (order.empty()) {
        return;
    }

    const auto at = std::ranges::find(order, hovered_cell_.row);
    const bool on_cell = at != order.end();
    const auto index = static_cast<std::int32_t>(on_cell ? at - order.begin() : 0);
    const auto last = static_cast<std::int32_t>(order.size()) - 1;
    const std::int32_t row = order[static_cast<std::size_t>(std::clamp(index + (on_cell ? rows : 0), 0, last))];
    const std::int32_t column = on_cell ? hovered_cell_.column + columns : 0;
    point_at({.column = std::clamp(column, 0, std::max(filled(row) - 1, 0)), .row = row});
}

// The grid and the cursor; the drawing is the front end's.
void WeaponPanel::rebuild(const sim::MatchState& match, std::int32_t player, bool playback) {
    const Hovered before = hovered();
    const bool on_alliance_row = alliance_under_cursor() >= -1;
    const std::int32_t alliance_row_offset = on_alliance_row ? to_fixed(ALLIANCE_ROW_HEIGHT - height_) + cursor_y_ : 0;
    const std::int32_t shown = alliance();
    grid_x_ = GRID_LEFT;
    grid_y_ = GRID_TOP;
    grid_ = WeaponGrid{};
    std::int32_t rows = 0;
    const sim::Settings& settings = match.settings;

    if ((playback && player == sim::SPECTATOR_PLAYER) || player_in_alliance(match, player, shown)) {
        const sim::AllianceInventory& stock = match.data.teams.inventories[static_cast<std::size_t>(shown)];

        for (std::int32_t group = 0; group < static_cast<std::int32_t>(WeaponGrid::MAX_ROWS); ++group) {
            std::int32_t count = 0;
            for (std::int32_t kind = FIRST_KIND; kind <= LAST_KIND && count < WeaponGrid::COLUMNS; ++kind) {
                const auto index = static_cast<std::size_t>(kind);
                if (this->count(match, index) != 0 &&
                    (stock.flags[index] >= -1 || !settings.rules().panel_hides_delayed()) &&
                    match.setup.weapons[index].hotkey_group == group) {
                    grid_.cells[static_cast<std::size_t>(rows)][static_cast<std::size_t>(count++)] =
                        sim::weapon_kind(kind);
                }
            }

            if (count != 0) {
                grid_.row_groups[static_cast<std::size_t>(rows++)] = group;
            }
        }
    }

    grid_.row_count = rows;
    grid_.column_count = WeaponGrid::COLUMNS;
    const std::int32_t below = multiple_alliances_ ? 27 : 6;
    width_ = std::min(grid_x_ + GRID_WIDTH, BUFFER_WIDTH);
    height_ = std::min(grid_y_ + line_height_ + CELL_SIZE * rows + below, BUFFER_HEIGHT);

    // An alliance shown that is not a live group leaves every row empty.
    for (std::int32_t index = 0; index < active_count_; ++index) {
        const std::int32_t alliance = active_[static_cast<std::size_t>(index)];
        if (std::bit_cast<std::uint32_t>(alliance) >= settings.alliance_count) {
            grid_ = WeaponGrid{.column_count = WeaponGrid::COLUMNS,
                               .row_count = static_cast<std::int32_t>(WeaponGrid::MAX_ROWS)};

            for (std::size_t row = 0; row < WeaponGrid::MAX_ROWS; ++row) {
                grid_.row_groups[row] = static_cast<std::int32_t>(row);
            }

            break;
        }
    }

    redraws_.assign(1, GridRedrawn{});
    hovered_cell_ = {.column = -1, .row = -1};

    if (multiple_alliances_ && on_alliance_row) {
        cursor_y_ = to_fixed(height_ - ALLIANCE_ROW_HEIGHT) + alliance_row_offset;
        move_cursor(cursor_x_, cursor_y_);
        return;
    }

    // The cursor keeps its place in its cell.
    std::int32_t offset_x = to_fixed((high(cursor_x_) - grid_x_ + 2) % CELL_SIZE - 20);
    std::int32_t offset_y = to_fixed((high(cursor_y_) - grid_y_ - 3) % CELL_SIZE - 22);

    if (high(cursor_y_) > CELL_SIZE * grid_.row_count) {
        offset_y = cursor_y_ - grid_.row_count * to_fixed(CELL_SIZE) + to_fixed(5);
    }

    std::int32_t column = 0;
    std::int32_t row = 0;
    bool found = false;

    if (before.weapon != sim::Weapon::NONE) {
        for (row = 0; row < grid_.row_count; ++row) {
            const std::int32_t group = grid_.row_groups[static_cast<std::size_t>(row)];
            if (group > before.group) {
                break;
            }

            if (group == before.group) {
                for (column = 0; column < grid_.column_count; ++column) {
                    if (grid_.cells[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)] == before.weapon) {
                        found = true;
                        break;
                    }
                }

                if (!found) {
                    column = 0;
                }

                break;
            }
        }
    }

    if (!found) {
        for (row = 0; row < grid_.row_count; ++row) {
            if (grid_.row_groups[static_cast<std::size_t>(row)] >= before.group) {
                break;
            }
        }

        if (row < grid_.row_count) {
            // The first row of its group or after: the same column, past the
            // weapons the row has.
            if (grid_.row_groups[static_cast<std::size_t>(row)] > before.group) {
                offset_y = to_fixed(-22);
            }

            column = before.column;

            while (column != grid_.column_count - 1 &&
                   grid_.cells[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)] != sim::Weapon::NONE) {
                ++column;
                offset_x = to_fixed(-20);
            }
        }
    }

    column = bounded(column, grid_.column_count);
    row = bounded(row, grid_.row_count);
    move_cursor(to_fixed(CELL_SIZE * column + grid_x_ + 18) + offset_x,
                to_fixed(CELL_SIZE * row + grid_y_ + 25) + offset_y);
}

void WeaponPanel::update(const sim::MatchState& match, std::int32_t player, bool playback, std::int32_t step) {
    const std::int32_t clamped = std::max(0, step);
    if (std::abs(slide_target_ - slide_) <= clamped) {
        slide_ = slide_target_;
    } else {
        slide_ += slide_target_ < slide_ ? -clamped : clamped;
    }

    if (!open_) {
        return;
    }

    if (stale_) {
        rebuild(match, player, playback);
        stale_ = false;
    }

    hovered_weapon_ = hovered().weapon;

    if (hovered_weapon_ != sim::Weapon::NONE && unusable(match, hovered_weapon_)) {
        hovered_weapon_ = sim::Weapon::NONE;
    }

    apply_motion();
}

}  // namespace wh::controls
