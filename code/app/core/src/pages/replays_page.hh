// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/game/replays/replay_facts.hh>
#include <wh/game/replays/replay_list.hh>
#include <wh/game/replays/replay_map.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the Replays page (pages/replays.rml) reads.
inline constexpr std::string_view REPLAYS_MODEL = "replays";
// The class every page has while the Replays page lists a recording, so
// its tabs lead down to the list (pages/menu.rcss).
inline constexpr std::string_view LISTED_CLASS = "replays-listed";

// The most recordings the page lists, the newest: a page lays out every row
// it has, and thousands of them stall it.
inline constexpr std::size_t MOST_REPLAYS_LISTED = 300;

// What the Replays page shows.
struct ReplaysShown {
    // Whether the game's folder is set and holds the game's files.
    bool has_game = false;
    std::span<const game::ReplayEntry> entries;
};

// The page's values: `rows`, a row a recording with its `title`, `kind` and
// `date`, the `action` that plays it and `old`, whether it's too old to play,
// for the first MOST_REPLAYS_LISTED of the entries; `listed`, whether there
// is a row; `count_note`, how many entries there are; `more`, whether there
// are entries past the rows, with `more_note` saying so; `old_note`, whether
// a row is too old to play; `play_hint`, whether the foot offers to play the
// lit row; `no_game`, whether the game's folder is to be set first; `empty`,
// whether the folder has no recording; `lit`, which the lit row's
// `focus-shows` sets to its action; and the card's values as
// replay_card_values names them, with no `card` yet.
[[nodiscard]] rmlui::PageValues replays_values(const ReplaysShown& shown);

// The id of the page's row `row`, counted from 0 from the top.
[[nodiscard]] std::string replay_row_id(std::size_t row);

// The values of the card that tells about the recording of the row `row` of
// `entries`, with the `facts` its file gave: `card`, that it shows; its
// `card_title`, the sides who played; `card_when`, its kind and date;
// `card_old`, whether it's too old to play, and `play_hint`, whether it
// isn't; `card_action`, the action that plays it, empty for one too old;
// `card_back`, its row's id, where the arrows go back to from the card;
// `place_note`, the row's place among the entries, "4 of 14"; `row_right`,
// the button's id, where Right on a row goes, "none" without a button;
// `card_facts`, whether the file was read; `card_teams`, a row a team with
// its `name`, its alliance's `colour` and its `worms`; `card_length`, how
// long the match runs, empty when the file doesn't tell; `card_made`,
// which game recorded it; `card_map_box`, whether the card keeps the map's
// room, which it does while the map is read, so the words under it stay put;
// and `card_map`, whether it shows a map, which it doesn't until
// show_replay_map gives it one. None for a row the page doesn't list.
[[nodiscard]] std::optional<rmlui::PageValues> replay_card_values(std::span<const game::ReplayEntry> entries,
                                                                  std::size_t row,
                                                                  const std::optional<game::ReplayFacts>& facts);

// The Replays page's model, with nothing listed. Made once, before a page
// that reads it shows.
[[nodiscard]] std::expected<void, std::string> add_replays_model(rmlui::UI& ui);

// The page shows `shown`, and the pages have LISTED_CLASS while it lists a
// recording.
void show_replays(rmlui::UI& ui, const ReplaysShown& shown);

// The card tells about the recording of the row `row` while the page lists
// it, with the `facts` its file gave.
void show_replay_card(rmlui::UI& ui, std::span<const game::ReplayEntry> entries, std::size_t row,
                      const std::optional<game::ReplayFacts>& facts);

// The card shows `picture` as the lit recording's map, or, without one, no
// map and no room for it.
void show_replay_map(rmlui::UI& ui, const std::optional<game::MapPicture>& picture);

// The row whose recording a page's action asks to play, counted from 0;
// none for any other action.
[[nodiscard]] std::optional<std::size_t> replay_chosen(std::string_view action);

}  // namespace wh::app
