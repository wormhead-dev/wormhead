// SPDX-License-Identifier: GPL-3.0-or-later
// The player's saved maps: the files in the game's User\SavedLevels and the
// folders in it, which WA's Map editor lists, loads, saves and deletes.
#pragma once

#include <wh/assets/maps/map.hh>
#include <wh/game/files/file_name.hh>
#include <wh/game/maps/map_edit.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

// The folder of the player's maps, by WA's own path.
inline constexpr std::string_view SAVED_LEVELS = "User\\SavedLevels";
// The most characters a map's name takes, as WA's editor box takes them.
inline constexpr std::size_t MOST_MAP_NAME = 255;

// What a row of the editor's list is.
enum class SavedMapKind : std::uint8_t {
    UP,      // "<..>": the folder above
    FOLDER,  // "<name>": a folder in this one
    MAP,     // a map file the editor loads
};

struct SavedMapEntry {
    SavedMapKind kind = SavedMapKind::MAP;
    // The folder's name, or the file's whole name with its extension, as
    // the game folder lists it, in the system's narrow encoding; empty for
    // UP.
    std::string name;

    // Defaulted in the source file. Inlined into a comparison of two lists
    // where one is empty, GCC 16.2 warns of a null dereference that cannot
    // happen.
    bool operator==(const SavedMapEntry&) const;
};

// The rows WA's editor lists in the folder `folder` names from the top (none
// for SavedLevels itself), as its scan and sort do: "<..>" first inside a
// folder; then the folders, "Capture" first at the top; then the maps, each in
// order ignoring case. Not a name with '<', '>' or '\', which WA leaves out. Of
// the maps, the island maps (.lev), the drawn maps (.bit) and the colour maps
// (.png, .cus, .img and land*.dat) are listed.
[[nodiscard]] std::vector<SavedMapEntry> saved_maps(const std::filesystem::path& game_folder,
                                                    std::span<const std::string> folder);

// A saved map loaded, and libpng's warnings about it, which WA's editor
// shows each in a box.
struct LoadedMap {
    MapEdit map;
    std::vector<std::string> warnings;
};

// The map `name` (its whole file name) in `folder`, loaded over `editing` as
// the editor loads it, by its extension:
// - a .lev: its header, quota 18, with an older file's terrain dated by
//   when it was written and its last word 0,
//   as the editor keeps none;
// - a .bit: its header as a .lev's, and its land, as a drawn map
//   (MapEdit::load_drawn). One no match could play, as its land isn't an LTRI
//   picture of 1920 x 696, doesn't load;
// - a .png: read_map_png's editor path, as a colour map (MapEdit::load_png),
//   not taking black for transparent when the picture asks;
// - a .cus: as a colour map (MapEdit::load_cus);
// - an .img or any .dat: read_editor_img's or read_editor_dat's picture, as
//   a colour map (MapEdit::load_picture).
// Why not, as the player can act on it.
[[nodiscard]] std::expected<LoadedMap, std::string> load_saved_map(const std::filesystem::path& game_folder,
                                                                   std::span<const std::string> folder,
                                                                   std::string_view name, const MapEdit& editing);

// The name a map saves as from what the player typed (typed_file_name),
// as the editor's Save takes its box's text: a last ".lev", ".bit",
// ".png", ".img" or ".cus" dropped.
[[nodiscard]] std::expected<std::string, FileNameError> saved_map_name(std::string_view typed);
// The file `map` saves as under `name` (saved_map_name's): "name.LEV" for a
// generated map, "name.BIT" for a drawn map, "name.PNG" for a colour map, as
// the editor's Save picks the extension by its mode.
[[nodiscard]] std::string saved_map_file(std::string_view name, const MapEdit& map);
// Whether that file is saved already, in any case: Save always saves at the
// top of SavedLevels.
[[nodiscard]] bool has_saved_map(const std::filesystem::path& game_folder, std::string_view name, const MapEdit& map);
// `map` saved as `name` (saved_map_name's) at the top of SavedLevels, as the
// editor's Save writes it: a .lev is the 40-byte header, its last word 0; a
// .bit is MapEdit::saved_bit's and a .png MapEdit::saved_png's. A file of that
// name is replaced whole, or left as it was. A colour map of more than
// assets::MOST_MAP_COLOURS colours isn't saved, as the editor cuts it first
// (MapEdit::cut_colours), nor one of a size
// no match plays. Why not, as the player can act on it.
[[nodiscard]] std::expected<void, std::string> save_map(const std::filesystem::path& game_folder, std::string_view name,
                                                        const MapEdit& map);
// The file `name` (its whole name) in `folder` taken away, as the editor's
// Delete does. Why not.
[[nodiscard]] std::expected<void, std::string> delete_saved_map(const std::filesystem::path& game_folder,
                                                                std::span<const std::string> folder,
                                                                std::string_view name);

}  // namespace wh::game
