// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/game/maps/map_edit.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the Map editor (pages/map-editor.rml) reads.
inline constexpr std::string_view MAP_EDITOR_MODEL = "mapedit";

// What the page shows of `edit`: its `shape` ("Island 1" to "Cavern 4", then
// "Shopper City" to "Shopper Fly"; "Drawn" for a drawn map none of them
// makes, or "Picture" for a colour map), `theme` ("Forest"), `bridges` and
// `objects` ("44 %") and `border` ("On" or "Off"); `colour`, whether it is a
// colour map, whose shapes and sliders are off; `drawn`, whether its shape is
// "Drawn", of which there is no new map; `too_many_colours`, whether it has
// more than 113 colours, which using or saving it cuts; and
// `unplayable_size`, whether it is of a size no match plays, which keeps it
// from being used or saved.
[[nodiscard]] rmlui::PageValues map_editor_values(const game::MapEdit& edit);

// The page's model with the match's first map, no map built
// (match_map_values), and `about`, the name of the lit control, which the
// controls set as they take the focus, so the footer tells about it. Made
// once, before the page shows.
[[nodiscard]] std::expected<void, std::string> add_map_editor_model(rmlui::UI& ui);

void show_map_editor(rmlui::UI& ui, const game::MapEdit& edit);

// What one of the page's controls asks of the map.
enum class MapChange : std::uint8_t {
    // A new map of the shape stepped to, or of the same shape: the app
    // rolls its seeds.
    SHAPE,
    ROLL,
    RESEED,
    THEME,
    BRIDGES,
    OBJECTS,
    BORDER,
    // The map is the match's.
    USE,
};

struct MapStep {
    MapChange change = MapChange::USE;
    match_setup::StepWay way = match_setup::StepWay::UP;

    bool operator==(const MapStep&) const = default;
};

// The change an action asks for: "mapedit:shape:", "mapedit:theme:",
// "mapedit:bridges:", "mapedit:objects:" or "mapedit:border:" and "up" or
// "down"; "mapedit:roll", "mapedit:reseed" or "mapedit:use". None for any
// other action.
[[nodiscard]] std::optional<MapStep> map_step(std::string_view action);

// Whether the step is refused: a colour map's shapes and sliders are off,
// as WA.exe's colour mode disables them; a drawn map of no shape has no other
// of its shape; and a colour map of a size no match plays isn't used.
[[nodiscard]] bool refused_map_change(const game::MapEdit& edit, const MapStep& step);

// The shape a SHAPE or ROLL step rolls a new map of, from the edit's.
[[nodiscard]] std::int32_t shape_rolled(const game::MapEdit& edit, const MapStep& step);

// The edit as the step leaves it. Whether the step was a change to it;
// SHAPE and ROLL, which wait for the app's seeds, and USE aren't.
bool change_map(game::MapEdit& edit, const MapStep& step);

}  // namespace wh::app
