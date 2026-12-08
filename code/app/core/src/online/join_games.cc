// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/join_games.hh>

#include <pages/join_game_page.hh>
#include <screens/menu_screen.hh>

#include <wh/protocol/wormnet/irc.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

// The Game tab, where the page opens with the focus.
constexpr std::string_view PAGE_TAB_ID = "tab-game";

// Whether `game` is the game `other` was in a list read before: WormNET
// keeps a game's id, and a host on the local network its address.
bool same_game(const wormnet::ListedGame& game, const wormnet::ListedGame& other) {
    return game.local_network == other.local_network && game.id == other.id && game.address == other.address &&
           game.port == other.port;
}

}  // namespace

JoinGames::JoinGames(wormnet::GameListOptions&& wormnet_options) : wormnet_(std::move(wormnet_options)) {}

void JoinGames::set_name(std::string_view name) {
    // A name WormNET knows by the same nick, as one with a space added, is
    // no new name there.
    const bool same_nick = protocol::wormnet::irc::nick_from(name) == protocol::wormnet::irc::nick_from(wormnet_.name);
    wormnet_.name = name;
    if (same_nick) {
        return;
    }

    // The list that read with the old name gives way to one made the next
    // time the page shows, which opens as at its first showing.
    list_.reset();
    reading_ = false;
    shown_ = false;
}

void JoinGames::light(std::string_view key) {
    const std::optional<std::size_t> row = join_lit(key);
    if (shown_ && row && *row < join_game_rows(local_, rooms_).size()) {
        remember(*row);
    }
}

std::optional<HostPlace> JoinGames::host_place(std::size_t row) const {
    const std::vector<JoinGameRow> rows = join_game_rows(local_, rooms_);
    if (row >= rows.size() || !is_head(rows[row])) {
        return std::nullopt;
    }

    const wormnet::ListedRoom* room = rows[row].room;
    return HostPlace{.room = room == nullptr ? std::nullopt : std::optional(room->name)};
}

std::optional<wormnet::ListedGame> JoinGames::game_at(std::size_t row) const {
    const std::vector<JoinGameRow> rows = join_game_rows(local_, rooms_);
    if (row >= rows.size() || is_head(rows[row])) {
        return std::nullopt;
    }

    return *rows[row].game;
}

void JoinGames::follow(rmlui::UI& ui, bool shown, std::uint64_t now_ms) {
    if (shown && !list_) {
        spdlog::info("the games to join are read from {}", wormnet_.host);
        list_ = std::make_unique<wormnet::GameList>(wormnet_);
        next_read_ = list_->next_read();
    }

    if (!list_) {
        return;
    }

    const auto now = static_cast<std::int64_t>(now_ms);
    if (std::exchange(read_asked_, false) && shown) {
        list_->refresh(now);
    }

    const bool was_reading = reading_ || list_->reading();
    if (shown || list_->reading()) {
        list_->update(now);
    }

    // A read that ran runs no more; one that started and ended within the
    // update is known by the time it set for the next.
    reading_ = list_->reading();
    const std::int64_t next_read = std::exchange(next_read_, list_->next_read());
    if (!reading_ && (was_reading || next_read != next_read_)) {
        spdlog::info("the games to join were read, {} listed: {}", list_->games().size(),
                     join_game_status_text(join_game_status(*list_, wormnet_, now)));
    }

    const bool opened = shown && !shown_;
    shown_ = shown;
    if (!shown) {
        return;
    }

    const std::string focused = MenuScreen::focused(ui);
    const bool on_tab = focused == PAGE_TAB_ID;
    const bool on_row = join_row(focused).has_value();
    if (opened) {
        awaits_games_ = true;
    } else if (!on_tab) {
        awaits_games_ = false;
    }

    // The lit row, where the list read again has it now.
    const bool listed_again = opened || !std::ranges::equal(list_->local_games(), local_) || list_->rooms() != rooms_;
    std::optional<std::size_t> light;
    if (listed_again) {
        const std::size_t before = lit_ ? lit_->row : 0;
        local_.assign(list_->local_games().begin(), list_->local_games().end());
        rooms_ = list_->rooms();
        const std::optional<std::size_t> found = find_lit();
        if (lit_ && found) {
            lit_->row = *found;
        } else {
            lit_.reset();
        }

        const std::vector<JoinGameRow> rows = join_game_rows(local_, rooms_);
        if (on_row) {
            // A lit row that went leaves the focus on the row in its place.
            light = found.value_or(std::min(before, rows.size() - 1));
        } else if (awaits_games_ && on_tab) {
            const auto game = std::ranges::find_if(rows, [](const JoinGameRow& row) { return row.game != nullptr; });
            light = found                ? found
                    : game == rows.end() ? std::nullopt
                                         : std::optional(static_cast<std::size_t>(std::distance(rows.begin(), game)));
        }
    }

    show_join_game(ui,
                   {.local = local_,
                    .rooms = rooms_,
                    .status = join_game_status(*list_, wormnet_, now),
                    .lit = light ? light : (lit_ ? std::optional(lit_->row) : std::nullopt)},
                   values_);
    if (light) {
        focus_row(ui, *light);
    }
}

void JoinGames::remember(std::size_t row) {
    const std::vector<JoinGameRow> rows = join_game_rows(local_, rooms_);
    const JoinGameRow& lit = rows.at(row);
    lit_ = Lit{.row = row,
               .game = lit.game == nullptr ? std::nullopt : std::optional(*lit.game),
               .room = lit.game == nullptr && lit.room != nullptr ? std::optional(lit.room->name) : std::nullopt};
}

void JoinGames::focus_row(rmlui::UI& ui, std::size_t row) {
    awaits_games_ = false;
    remember(row);
    // The rows are there from the update after the list is set.
    ui.refresh();
    if (!MenuScreen::focus(ui, join_row_id(row))) {
        spdlog::warn("the WormNET page's row {} takes no focus", row);
    }
}

std::optional<std::size_t> JoinGames::find_lit() const {
    if (!lit_) {
        return std::nullopt;
    }

    const std::vector<JoinGameRow> rows = join_game_rows(local_, rooms_);
    const auto same = std::ranges::find_if(rows, [this](const JoinGameRow& row) {
        if (lit_->game) {
            return row.game != nullptr && same_game(*row.game, *lit_->game);
        }
        if (row.game != nullptr) {
            return false;
        }
        return lit_->room ? row.room != nullptr && row.room->name == *lit_->room : row.room == nullptr;
    });
    if (same == rows.end()) {
        return std::nullopt;
    }

    return static_cast<std::size_t>(std::distance(rows.begin(), same));
}

}  // namespace wh::app
