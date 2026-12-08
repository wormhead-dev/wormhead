// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/game/maps/match_map.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <expected>
#include <string>
#include <string_view>

namespace wh::app {

// The picture of the match's map Match setup shows (pages/match-setup.rml),
// and the Map editor's map (pages/map-editor.rml).
inline constexpr std::string_view MATCH_MAP_PICTURE = "match-map";
// What the Map window's New random map row asks for.
inline constexpr std::string_view NEW_MAP_ACTION = "map:new";

// What the Map window shows of the match's map, as `built` (MatchMaps::
// built): `map_shown` once it is built, with its `map_theme` ("-Beach") and
// `map_places` ("32 worm places"); `map_failed` when it can't be built;
// neither while it builds.
[[nodiscard]] rmlui::PageValues match_map_values(const std::expected<game::MatchMap, std::string>* built);

// What kind of map `map` is, as Match setup's Map window says (`map_kind`):
// "Random map", "Generated map", "Library map" or "Map file"; and a library
// map's name (`map_name`), empty for the others.
[[nodiscard]] rmlui::PageValues map_kind_values(const game::MatchMapSource& map);

// On Match setup, what kind of map the match's map is (map_kind_values).
void show_map_kind(rmlui::UI& ui, const game::MatchMapSource& map);

// The page whose model is `model`, Match setup's or the Map editor's, shows
// the map as `built`, its picture once it's built.
void show_match_map(rmlui::UI& ui, std::string_view model, const std::expected<game::MatchMap, std::string>* built);

}  // namespace wh::app
