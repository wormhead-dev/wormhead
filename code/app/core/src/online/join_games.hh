// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <online/host_place.hh>

#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>
#include <wh/wormnet/game_list.hh>
#include <wh/wormnet/listed_game.hh>
#include <wh/wormnet/server/listed_room.hh>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::app {

// The games the WormNET page lists room by room (pages/join-game.rml). They
// are read from the first time the page shows and for as long as it shows;
// a read that runs as the page goes is carried to its end, and no new one
// starts until the page is back. The page first opens with the first game
// lit, and the focus stays with the lit row, a game or a room's head, as
// the list changes around it; opened again, the page lights the row lit
// last, or the first game if that row is gone.
class JoinGames {
public:
    // `wormnet_options` is WormNET's server and where the local network is asked.
    // Nothing is asked before the page first shows.
    explicit JoinGames(wormnet::GameListOptions&& wormnet_options);

    // The page's X: WormNET's games are read again at the next follow().
    void read_again() { read_asked_ = true; }

    // The player's new name: from the next time the page shows, the games
    // are read with it, by a list made anew. A name with the same WormNET
    // nick as the last keeps the list.
    void set_name(std::string_view name);

    // A row of the page took the focus: `key` is what the row's focus-shows
    // set the page's `lit` to.
    void light(std::string_view key);

    // Where a game is hosted from the page's row `row`, a head: its room, or
    // the local network. None for a game's row.
    [[nodiscard]] std::optional<HostPlace> host_place(std::size_t row) const;

    // The game of the page's row `row`, which JOIN GAME joins. None for a
    // head.
    [[nodiscard]] std::optional<wormnet::ListedGame> game_at(std::size_t row) const;

    // Once a frame, at `now_ms` on the app's clock; `shown` while the
    // WormNET page is the menu's page.
    void follow(rmlui::UI& ui, bool shown, std::uint64_t now_ms);

private:
    // The row lit last, found again in the list read anew.
    struct Lit {
        // Its place from the top.
        std::size_t row = 0;
        // A game's row: the game. A head: its room's name, none for the
        // local network's.
        std::optional<wormnet::ListedGame> game;
        std::optional<std::string> room;
    };

    // The page's row `row` is lit from now on.
    void remember(std::size_t row);
    // The focus on the page's row `row`, lit from now on.
    void focus_row(rmlui::UI& ui, std::size_t row);
    // Where the lit row is in the list now, if it is still there.
    [[nodiscard]] std::optional<std::size_t> find_lit() const;

    wormnet::GameListOptions wormnet_;
    std::unique_ptr<wormnet::GameList> list_;
    // What the page shows: the local network's games, WormNET's rooms, and
    // the values it has.
    std::vector<wormnet::ListedGame> local_;
    std::vector<wormnet::ListedRoom> rooms_;
    rmlui::PageValues values_;
    std::optional<Lit> lit_;
    // Whether a read of WormNET ran at the last frame, and when the next
    // one starts by itself, as last seen: the end of a read is logged.
    bool reading_ = false;
    std::int64_t next_read_ = 0;
    bool shown_ = false;
    // The page opened with no row to light, and waits on its tab for a game.
    bool awaits_games_ = false;
    bool read_asked_ = false;
};

}  // namespace wh::app
