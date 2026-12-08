// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the Map library (pages/map-library.rml) reads.
inline constexpr std::string_view MAP_LIBRARY_MODEL = "library";

// What the page shows of the map library's `maps` (game::library_maps), the
// map `chosen` among them, if it is one: `rows`, a row each in the list's
// order, with its `key` ("m0"), `name`, `action` ("library:0"), whether it is
// a `cavern` (WA's flag for Horny, Junk and Tech) and the `chosen` one; and
// `count_note` ("52 maps"). Opened `over_lobby`, the map chosen is the game
// hosted's (`chosen_line`), and back goes to the lobby (`back_hint`); else
// they are Match setup's.
[[nodiscard]] rmlui::PageValues map_library_values(std::span<const std::string_view> maps,
                                                   std::optional<std::string_view> chosen, bool over_lobby);

// The page's model with no maps, no map built (match_map_values), and `lit`,
// the key of the lit row, which the rows set as they take the focus, so the
// card and the app follow it. Made once, before the page shows.
[[nodiscard]] std::expected<void, std::string> add_map_library_model(rmlui::UI& ui);

void show_map_library(rmlui::UI& ui, std::span<const std::string_view> maps, std::optional<std::string_view> chosen,
                      bool over_lobby);

// The id of the row at `place`.
[[nodiscard]] std::string library_row_id(std::size_t place);

// The row a row's action asks to choose: "library:" and its place. None for
// any other action.
[[nodiscard]] std::optional<std::size_t> library_map_chosen(std::string_view action);

// The row a `lit` key names: "m" and its place. None for any other text.
[[nodiscard]] std::optional<std::size_t> library_map_lit(std::string_view key);

}  // namespace wh::app
