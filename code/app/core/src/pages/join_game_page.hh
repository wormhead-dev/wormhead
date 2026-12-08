// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>
#include <wh/wormnet/game_list.hh>
#include <wh/wormnet/listed_game.hh>
#include <wh/wormnet/server/listed_room.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::app {

// The data model the WormNET page (pages/join-game.rml) reads.
inline constexpr std::string_view JOIN_GAME_MODEL = "join";
// What the page's X asks for: WormNET's games read again now.
inline constexpr std::string_view READ_GAMES_ACTION = "join:read";

// How WormNET's side of the list stands, as the page's status line tells it.
struct JoinGameStatus {
    wormnet::ListStatus status = wormnet::ListStatus::CONNECTING;
    // A read of WormNET runs.
    bool reading = false;
    // WormNET's server, by the name it is asked at.
    std::string server;
    // What the server said as it refused, when it said something.
    std::string server_message;
    // The nick WormNET was asked to take.
    std::string nick;
    // Whole seconds since the games were last read, none before the first
    // time; and until the next read starts by itself.
    std::optional<std::int64_t> read_ago_s;
    std::int64_t next_read_in_s = 0;

    bool operator==(const JoinGameStatus&) const = default;
};

// How `list` stands at `now`, in milliseconds on the list's own clock.
// `wormnet_options` is what the list was made with: the server's name is its host,
// and the nick is made from its name.
[[nodiscard]] JoinGameStatus join_game_status(const wormnet::GameList& list,
                                              const wormnet::GameListOptions& wormnet_options, std::int64_t now);

// The status line's words: the server's name while it gives its games, or
// why it gives none.
[[nodiscard]] std::string join_game_status_text(const JoinGameStatus& status);

// What the WormNET page shows.
struct JoinGameShown {
    // The local network's games.
    std::span<const wormnet::ListedGame> local;
    // WormNET's rooms, each with its games.
    std::span<const wormnet::ListedRoom> rooms;
    JoinGameStatus status;
    // The row lit last, counted from 0 from the top.
    std::optional<std::size_t> lit;
};

// A row of the WormNET page's list: a section's head, or a game.
struct JoinGameRow {
    // The room the row heads, or the game's room; none in the local
    // network's section.
    const wormnet::ListedRoom* room = nullptr;
    // The game; none for a head.
    const wormnet::ListedGame* game = nullptr;
};

// The list's rows, from the top: the local network's head and its games,
// then each room's head and its games. They point into `local` and `rooms`.
[[nodiscard]] std::vector<JoinGameRow> join_game_rows(std::span<const wormnet::ListedGame> local,
                                                      std::span<const wormnet::ListedRoom> rooms);

// Whether `row` is a section's head, the local network's or a room's, where
// a game is hosted.
[[nodiscard]] bool is_head(const JoinGameRow& row);

// The page's values: `rows`, the list's rows, a section's head or a game,
// each with every field: `head`, whether it is a section's head; a head's
// `title`, "Local network" or the room's name, `topic`, the room's,
// `players`, how many are in the room ("27 players"), `local`, whether it
// is the local network's, and `empty_note`, what the section has under it
// when it lists no game; a game's `name`, its `host` line ("Hosted by
// Olek"), the host's `country` in two letters (empty when the game names
// none), and `password`, whether it asks for one; and `first` and `last`,
// whether it is the first or the last row. A row's place among the rows is
// its key: its focus-shows sets `lit` to it.
// `place_note`, the lit game's place among the games, "2 of 8", or how
// many there are; `tray_note`, what the list says under its rows: while
// WormNET gives none, that the local network's still show; `dot`, the
// status line's dot: "up", "down" or "waiting"; `status`, the status
// line's words, and `read_note`, when the games were read or will be;
// `read_hint`, what X does; `help`, the footer's line on the lit row;
// `join_up`, what is up from JOIN GAME: the lit row, or the last row when
// none is lit; `host_hint`, whether the lit row is a head, which hosts a
// game in its section; `can_join`, whether the lit row is a game, and
// `join_action`, what JOIN GAME asks for then: "join:game:" and the row's
// key, as the row itself does as it is pressed (join_asked), else nothing;
// and `lit`, which a row's `focus-shows` sets to its key. A head asks for
// "join:host:" and its key as it is pressed (host_asked).
[[nodiscard]] rmlui::PageValues join_game_values(const JoinGameShown& shown);

// The id of the list's row `row`, counted from 0 from the top.
[[nodiscard]] std::string join_row_id(std::size_t row);

// The row the element with `id` is; none for any other element.
[[nodiscard]] std::optional<std::size_t> join_row(std::string_view id);

// The row a `lit` text names; none for any other text.
[[nodiscard]] std::optional<std::size_t> join_lit(std::string_view key);

// The row whose head asked for a game hosted in its section; none for any
// other action.
[[nodiscard]] std::optional<std::size_t> host_asked(std::string_view action);

// The row whose game, or JOIN GAME for it, asked for the game to be joined;
// none for any other action.
[[nodiscard]] std::optional<std::size_t> join_asked(std::string_view action);

// The WormNET page's model, with no game listed. Made once, before a
// page that reads it shows.
[[nodiscard]] std::expected<void, std::string> add_join_game_model(rmlui::UI& ui);

// The page shows `shown`: of `values`, what it showed last, only the values
// that changed are set, as the status line's seconds change every second.
void show_join_game(rmlui::UI& ui, const JoinGameShown& shown, rmlui::PageValues& values);

}  // namespace wh::app
