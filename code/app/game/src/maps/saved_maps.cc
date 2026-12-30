// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/maps/saved_maps.hh>

#include <files/write_failure.hh>

#include <wh/assets/maps/ltri_picture.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/colour_cut.hh>
#include <wh/assets/pictures/editor_picture.hh>
#include <wh/assets/pictures/paletted_picture.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/files/file_name.hh>
#include <wh/game/maps/map_edit.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/ids/ascii.hh>
#include <wh/sdl/files/folders.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

// The extensions the editor's Save writes: an island map's, a drawn map's and
// a colour map's.
constexpr std::string_view ISLAND_EXTENSION = ".LEV";
constexpr std::string_view DRAWN_EXTENSION = ".BIT";
constexpr std::string_view COLOUR_EXTENSION = ".PNG";
// The ones it lists and loads here; of .dat files, it lists only land*.dat,
// but loads any.
constexpr std::array<std::string_view, 5> LOADED_EXTENSIONS{".lev", ".bit", ".png", ".cus", ".img"};
constexpr std::string_view CUS_EXTENSION = ".cus";
constexpr std::string_view IMG_EXTENSION = ".img";
constexpr std::string_view DAT_EXTENSION = ".dat";
constexpr std::string_view LAND_PREFIX = "land";
// The extensions the editor's Save drops from the name typed.
constexpr std::array<std::string_view, 5> MAP_EXTENSIONS{".lev", ".bit", ".png", ".img", ".cus"};
// The folder WA's list pins first at the top of SavedLevels.
constexpr std::string_view CAPTURE = "Capture";

// SavedLevels' folder `folder`, as the game folder's relative path.
std::string folder_path(std::span<const std::string> folder) {
    std::string path(SAVED_LEVELS);
    for (const std::string& name : folder) {
        path += '\\';
        path += name;
    }

    return path;
}

std::string file_path(std::span<const std::string> folder, std::string_view name) {
    return std::format("{}\\{}", folder_path(folder), name);
}

// The file's path to tell the player, in UTF-8.
std::string shown_path(const std::string& relative) { return filesystem::utf8_file_name(relative).value_or(relative); }

bool loaded_map(std::string_view name) {
    const bool land =
        ids::starts_with_ignoring_case(name, LAND_PREFIX) && ids::ends_with_ignoring_case(name, DAT_EXTENSION);
    return land || std::ranges::any_of(LOADED_EXTENSIONS, [name](std::string_view extension) {
               return ids::ends_with_ignoring_case(name, extension);
           });
}

// The header a .lev or a .bit starts with, its terrain dated by the file's
// write time.
std::expected<assets::MapHeader, std::string> level_header(const filesystem::GameFolder& files,
                                                           const std::string& relative,
                                                           std::span<const std::uint8_t> bytes) {
    auto header = assets::read_lev(bytes);
    if (!header) {
        return std::unexpected(std::format("{} can't be read: it is cut short", shown_path(relative)));
    }

    // A file whose time can't be read counts as new: its terrain stays.
    const auto path = files.path_of(relative, false);
    const std::uint64_t written =
        (path ? sdl::file_write_time(*path) : std::nullopt).value_or(std::numeric_limits<std::uint64_t>::max());
    header->terrain_word = assets::pack_terrain(assets::date_legacy_terrain(header->terrain_word, written));
    // The editor keeps no last word: its Save and its OK write 0 there.
    header->reserved = 0;
    return *header;
}

std::expected<LoadedMap, std::string> island_map(const filesystem::GameFolder& files, const std::string& relative,
                                                 std::span<const std::uint8_t> bytes) {
    return level_header(files, relative, bytes).transform([](const assets::MapHeader& header) {
        return LoadedMap{.map = MapEdit(MatchMapSource(header)), .warnings = {}};
    });
}

std::expected<LoadedMap, std::string> drawn_map(const filesystem::GameFolder& files, const std::string& relative,
                                                std::span<const std::uint8_t> bytes, const MapEdit& editing) {
    const auto header = level_header(files, relative, bytes);
    if (!header) {
        return std::unexpected(header.error());
    }

    // As the match reads it.
    auto thm = assets::read_thm(assets::write_drawn_thm(*header, bytes.subspan(assets::MAP_HEADER_BYTES)));
    const auto land =
        thm ? assets::ltri::decode(thm->ltri_picture) : std::unexpected(assets::ltri::DecodeFailure::SHORT_HEADER);
    if (!thm || !land || land->width != assets::CLASSIC_MAP_WIDTH || land->height != assets::CLASSIC_MAP_HEIGHT) {
        return std::unexpected(std::format("{} can't be loaded: it isn't a drawn map", shown_path(relative)));
    }

    // Bytes after the picture's end draw nothing, and could make the file too
    // large for the players of a hosted game.
    thm->ltri_picture.resize(assets::ltri::HEADER_SIZE + land->stream_size);
    LoadedMap loaded{.map = editing, .warnings = {}};
    loaded.map.load_drawn(*header, std::move(thm->ltri_picture));
    return loaded;
}

std::expected<LoadedMap, std::string> png_map(const std::string& relative, std::span<const std::uint8_t> bytes,
                                              const MapEdit& editing) {
    auto picture = assets::read_map_png(bytes, assets::MapPngOptions{.mode = assets::MapReadMode::EDITOR});
    if (!picture) {
        return std::unexpected(std::format("{} can't be loaded: it isn't a map picture", shown_path(relative)));
    }

    LoadedMap loaded{.map = editing, .warnings = std::move(picture->warnings)};
    picture->warnings.clear();
    loaded.map.load_png(std::move(*picture));
    return loaded;
}

std::expected<LoadedMap, std::string> cus_map(const std::string& relative, std::span<const std::uint8_t> bytes,
                                              const MapEdit& editing) {
    auto map = assets::read_cus(bytes);
    if (!map) {
        return std::unexpected(std::format("{} can't be read: it is cut short", shown_path(relative)));
    }

    LoadedMap loaded{.map = editing, .warnings = {}};
    loaded.map.load_cus(std::move(*map));
    return loaded;
}

// An .img or a .dat, which loads as a colour map, or why not.
std::expected<LoadedMap, std::string> editor_picture_map(
    const std::string& relative, std::expected<assets::PalettedPicture, assets::EditorPictureError>&& picture,
    const MapEdit& editing) {
    if (!picture) {
        return std::unexpected(std::format("{} can't be loaded: it isn't a map picture", shown_path(relative)));
    }

    LoadedMap loaded{.map = editing, .warnings = {}};
    loaded.map.load_picture(std::move(picture).value());
    return loaded;
}

}  // namespace

bool SavedMapEntry::operator==(const SavedMapEntry&) const = default;

std::vector<SavedMapEntry> saved_maps(const std::filesystem::path& game_folder, std::span<const std::string> folder) {
    const filesystem::GameFolder files(game_folder);
    const std::string path = folder_path(folder);
    std::vector<SavedMapEntry> rows;
    if (!folder.empty()) {
        rows.push_back(SavedMapEntry{.kind = SavedMapKind::UP, .name = {}});
    }

    const std::size_t first_folder = rows.size();
    for (std::string& name : files.entries(path, filesystem::EntryKind::FOLDERS)) {
        if (listed_name(name)) {
            rows.push_back(SavedMapEntry{.kind = SavedMapKind::FOLDER, .name = std::move(name)});
        }
    }

    if (folder.empty()) {
        const auto folders = std::span(rows).subspan(first_folder);
        const auto capture = std::ranges::find_if(
            folders, [](const SavedMapEntry& row) { return ids::equal_ignoring_case(row.name, CAPTURE); });
        std::ranges::rotate(folders.begin(), capture, capture == folders.end() ? capture : capture + 1);
    }

    for (std::string& name : files.entries(path, filesystem::EntryKind::FILES)) {
        if (listed_name(name) && loaded_map(name)) {
            rows.push_back(SavedMapEntry{.kind = SavedMapKind::MAP, .name = std::move(name)});
        }
    }

    return rows;
}

std::expected<LoadedMap, std::string> load_saved_map(const std::filesystem::path& game_folder,
                                                     std::span<const std::string> folder, std::string_view name,
                                                     const MapEdit& editing) {
    const filesystem::GameFolder files(game_folder);
    const std::string relative = file_path(folder, name);
    const auto bytes = files.read(relative);
    if (!bytes) {
        return std::unexpected(std::format("{} can't be read", shown_path(relative)));
    }

    if (ids::ends_with_ignoring_case(name, ISLAND_EXTENSION)) {
        return island_map(files, relative, *bytes);
    }
    if (ids::ends_with_ignoring_case(name, DRAWN_EXTENSION)) {
        return drawn_map(files, relative, *bytes, editing);
    }
    if (ids::ends_with_ignoring_case(name, CUS_EXTENSION)) {
        return cus_map(relative, *bytes, editing);
    }
    if (ids::ends_with_ignoring_case(name, IMG_EXTENSION)) {
        return editor_picture_map(relative, assets::read_editor_img(*bytes), editing);
    }
    if (ids::ends_with_ignoring_case(name, DAT_EXTENSION)) {
        return editor_picture_map(relative, assets::read_editor_dat(*bytes), editing);
    }
    return png_map(relative, *bytes, editing);
}

std::expected<std::string, FileNameError> saved_map_name(std::string_view typed) {
    return typed_file_name(typed, MAP_EXTENSIONS, MOST_MAP_NAME);
}

std::string saved_map_file(std::string_view name, const MapEdit& map) {
    if (map.colour()) {
        return std::format("{}{}", name, COLOUR_EXTENSION);
    }

    return std::format("{}{}", name, map.drawn() ? DRAWN_EXTENSION : ISLAND_EXTENSION);
}

bool has_saved_map(const std::filesystem::path& game_folder, std::string_view name, const MapEdit& map) {
    return filesystem::GameFolder(game_folder).read(file_path({}, saved_map_file(name, map))).has_value();
}

std::expected<void, std::string> save_map(const std::filesystem::path& game_folder, std::string_view name,
                                          const MapEdit& map) {
    const std::string relative = file_path({}, saved_map_file(name, map));
    std::vector<std::uint8_t> bytes;
    // The editor cuts a map's colours before it saves it, as WA.exe does. This
    // guards any other caller: WA.exe never saves more.
    if (map.too_many_colours()) {
        return std::unexpected(std::format("{} isn't saved: the map has more than {} colours", shown_path(relative),
                                           assets::MOST_MAP_COLOURS));
    }
    // Its PNG wouldn't load again.
    if (map.unplayable_size()) {
        const auto& picture = map.picture().value();
        return std::unexpected(std::format("{} isn't saved: no match plays a map of {} x {}", shown_path(relative),
                                           picture.width, picture.height));
    }
    if (auto png = map.saved_png()) {
        bytes = std::move(*png);
    } else if (auto bit = map.saved_bit()) {
        bytes = std::move(*bit);
    } else {
        assets::MapHeader saved = map.map();
        saved.reserved = 0;
        const auto header = assets::write_map_header(saved);
        bytes.assign(header.begin(), header.end());
    }

    if (const auto written = filesystem::GameFolder(game_folder).save(relative, bytes); !written) {
        return std::unexpected(write_failure(shown_path(relative), "written", written.error()));
    }

    return {};
}

std::expected<void, std::string> delete_saved_map(const std::filesystem::path& game_folder,
                                                  std::span<const std::string> folder, std::string_view name) {
    const std::string relative = file_path(folder, name);
    if (const auto removed = filesystem::GameFolder(game_folder).remove(relative); !removed) {
        return std::unexpected(write_failure(shown_path(relative), "deleted", removed.error()));
    }

    return {};
}

}  // namespace wh::game
