// SPDX-License-Identifier: GPL-3.0-or-later
// What the Map editor's window of saved maps shows (pages/map-editor.rml),
// and what its controls ask for.
#pragma once

#include <pages/map_files_window.hh>

#include <wh/game/files/file_name.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// The id of the list's row `row`: "saved-map-0" and on.
[[nodiscard]] std::string saved_map_row_id(std::size_t row);
// The row an id names, none for another id.
[[nodiscard]] std::optional<std::size_t> saved_map_row(std::string_view id);

// What the page shows of `window`: `files_window` ("", "list", "save",
// "delete", "import" or "fit"); the lists' `files_title`, `files_place`
// ("SavedLevels", "SavedLevels \ Caves" or "User \ Import"), `files_rows`
// (each its `id`, `name`, `kind` "up", "folder", "map" or "picture",
// `action`, and the ids `up` and `down` its arrows go to), `files_empty`,
// `files_none`, what an empty list says, and `files_last`, where up from
// CANCEL goes; the name's `files_name`, `files_note`, `files_refused`,
// `files_button` and `files_hint`; the question's `files_delete`; the
// question of fit's `files_question`, `files_stretch` and `files_centre`; and
// `files_back`, what back does.
[[nodiscard]] rmlui::PageValues map_files_values(const MapFilesWindow& window);
void show_map_files(rmlui::UI& ui, const MapFilesWindow& window);

// What the line under the name says of why it can't be a map's.
[[nodiscard]] std::string_view map_name_refusal(game::FileNameError error);

// What an action of the window's controls, or of the editor's rows, asks
// for: "mapfiles:load", "mapfiles:import", "mapfiles:save-as",
// "mapfiles:row:" and the row, "mapfiles:stretch", "mapfiles:place",
// "mapfiles:delete" (the lit row, which the screen fills in), "mapfiles:name:"
// and the name as it is typed, "mapfiles:save" or "mapfiles:save:" and the
// name (Enter in its box), "mapfiles:delete-file" and "mapfiles:cancel".
// None for any other action.
[[nodiscard]] std::optional<MapFilesAction> map_files_action(std::string_view action);

}  // namespace wh::app
