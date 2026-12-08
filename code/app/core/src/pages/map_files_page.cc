// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/map_files_page.hh>

#include <pages/map_editor_page.hh>
#include <pages/map_files_window.hh>

#include <wh/assets/pictures/import_picture.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/files/file_name.hh>
#include <wh/game/maps/saved_maps.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <spdlog/spdlog.h>

#include <array>
#include <charconv>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace wh::app {

namespace {

constexpr std::string_view ROW_ID = "saved-map-";
constexpr std::string_view ROW_ACTION = "mapfiles:row:";
constexpr std::string_view NAME_ACTION = "mapfiles:name:";
constexpr std::string_view SAVE_ACTION = "mapfiles:save";
constexpr std::string_view SAVE_TYPED_ACTION = "mapfiles:save:";
// Where the list goes from its first row and its last: the button under it.
constexpr std::string_view CANCEL_ID = "files-cancel";

struct NamedAsk {
    std::string_view action;
    MapFilesAsk ask;
};

constexpr std::array<NamedAsk, 8> PLAIN_ASKS{{
    {.action = "mapfiles:load", .ask = MapFilesAsk::LOAD},
    {.action = "mapfiles:import", .ask = MapFilesAsk::IMPORT},
    {.action = "mapfiles:stretch", .ask = MapFilesAsk::STRETCH},
    {.action = "mapfiles:place", .ask = MapFilesAsk::PLACE},
    {.action = "mapfiles:save-as", .ask = MapFilesAsk::SAVE_AS},
    {.action = "mapfiles:delete", .ask = MapFilesAsk::DELETE},
    {.action = "mapfiles:delete-file", .ask = MapFilesAsk::DELETE_FILE},
    {.action = "mapfiles:cancel", .ask = MapFilesAsk::CANCEL},
}};

std::string_view window_name(const MapFilesWindow& window) {
    if (!window.kind()) {
        return "";
    }

    switch (*window.kind()) {
    case MapFilesWindow::Kind::LIST:
        return "list";
    case MapFilesWindow::Kind::SAVE:
        return "save";
    case MapFilesWindow::Kind::DELETE:
        return "delete";
    case MapFilesWindow::Kind::IMPORT:
        return "import";
    case MapFilesWindow::Kind::FIT:
        break;
    }

    return "fit";
}

bool importing(const MapFilesWindow& window) { return window.kind() == MapFilesWindow::Kind::IMPORT; }

bool larger(const MapFilesWindow& window) { return window.fit_size() == assets::ImportSize::LARGER; }

// A name on disk, in UTF-8 to show.
std::string shown(const std::string& name) { return filesystem::utf8_file_name(name).value_or(name); }

std::string place(const MapFilesWindow& window) {
    if (importing(window)) {
        return "User \\ Import";
    }

    std::string text = "SavedLevels";
    for (const std::string& folder : window.folder()) {
        text += " \\ ";
        text += shown(folder);
    }

    return text;
}

std::string_view kind_name(game::SavedMapKind kind) {
    switch (kind) {
    case game::SavedMapKind::UP:
        return "up";
    case game::SavedMapKind::FOLDER:
        return "folder";
    case game::SavedMapKind::MAP:
        break;
    }

    return "map";
}

rmlui::PageRows rows(const MapFilesWindow& window) {
    const auto listed = window.rows();
    rmlui::PageRows shown_rows;
    for (std::size_t row = 0; row < listed.size(); ++row) {
        const game::SavedMapEntry& entry = listed[row];
        shown_rows.push_back(rmlui::PageFields{
            {"id", saved_map_row_id(row)},
            {"name", entry.kind == game::SavedMapKind::UP ? std::string("Up a folder") : shown(entry.name)},
            {"kind", std::string(importing(window) ? "picture" : kind_name(entry.kind))},
            {"action", std::format("{}{}", ROW_ACTION, row)},
            {"up", row == 0 ? std::string("none") : std::format("#{}", saved_map_row_id(row - 1))},
            {"down",
             row + 1 == listed.size() ? std::format("#{}", CANCEL_ID) : std::format("#{}", saved_map_row_id(row + 1))},
        });
    }

    return shown_rows;
}

// What back does.
std::string back(const MapFilesWindow& window) {
    if (window.kind() == MapFilesWindow::Kind::DELETE) {
        return "Back to the list";
    }

    if (window.kind() == MapFilesWindow::Kind::FIT) {
        return larger(window) ? "Crop" : "Centre";
    }

    return "Close";
}

// The question of fit, which WA.exe asks in its own words (dialog 300).
std::string fit_question(const MapFilesWindow& window) {
    if (larger(window)) {
        return "The picture is larger than a map, 1920 x 696. Shrink it to fit, or crop it to its middle?";
    }

    return "The picture is smaller than a map, 1920 x 696. Stretch it to fill the map, or centre it?";
}

// The line under the name.
std::string save_note(const MapFilesWindow& window) {
    if (window.refused()) {
        return std::string(map_name_refusal(*window.refused()));
    }

    if (window.asks_over()) {
        return std::format("{} is saved already. Save over it?", window.typed());
    }

    return "It goes in the game's SavedLevels folder, where Worms Armageddon finds it too.";
}

// What the window shows while Import works, as WA.exe's Import shows a line
// at each step.
std::string work_line(const MapFilesWindow& window) {
    switch (window.work()) {
    case MapFilesWindow::Work::NONE:
        break;
    case MapFilesWindow::Work::READ:
        return "Reading the picture…";
    case MapFilesWindow::Work::CUT:
        return std::format("Cutting the picture's colours to {}…", assets::IMPORT_COLOURS);
    }

    return {};
}

}  // namespace

std::string saved_map_row_id(std::size_t row) { return std::format("{}{}", ROW_ID, row); }

std::optional<std::size_t> saved_map_row(std::string_view id) {
    if (!id.starts_with(ROW_ID)) {
        return std::nullopt;
    }

    const std::string_view digits = id.substr(ROW_ID.size());
    std::size_t row = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), row);
    if (error != std::errc() || end != digits.data() + digits.size() || digits.empty()) {
        return std::nullopt;
    }

    return row;
}

std::string_view map_name_refusal(game::FileNameError error) {
    switch (error) {
    case game::FileNameError::EMPTY:
        return "Type a name first.";
    case game::FileNameError::TOO_LONG:
        return "A name takes 255 characters at most.";
    case game::FileNameError::CHARACTER:
        return "A name can't hold \\ / : * ? \" < > |.";
    case game::FileNameError::DEVICE:
        return "Windows keeps that name for a device: choose another.";
    case game::FileNameError::CODE_PAGE:
        break;
    }

    return "This name has a letter the game can't use on this computer.";
}

rmlui::PageValues map_files_values(const MapFilesWindow& window) {
    const bool saving = window.kind() == MapFilesWindow::Kind::SAVE;
    const bool over = saving && window.asks_over();
    return {
        {"files_window", std::string(window_name(window))},
        {"files_title", std::string(importing(window) ? "Pictures to import" : "Saved maps")},
        {"files_none",
         std::string(importing(window) ? "No pictures here. Put a .bmp, .jpg, .pcx or .tga file in this folder."
                                       : "No saved maps here.")},
        {"files_place", place(window)},
        {"files_rows", rows(window)},
        {"files_empty", window.rows().empty()},
        {"files_last",
         window.rows().empty() ? std::string("none") : std::format("#{}", saved_map_row_id(window.rows().size() - 1))},
        {"files_name", window.typed()},
        {"files_note", saving ? save_note(window) : std::string()},
        {"files_refused", saving && (window.refused().has_value() || window.asks_over())},
        {"files_button", std::string(over ? "SAVE OVER IT" : "SAVE")},
        {"files_hint", std::string(over ? "Save over it" : "Save")},
        {"files_back", back(window)},
        {"files_question", fit_question(window)},
        {"files_stretch", std::string(larger(window) ? "SHRINK" : "STRETCH")},
        {"files_centre", std::string(larger(window) ? "CROP" : "CENTRE")},
        {"files_delete", window.kind() == MapFilesWindow::Kind::DELETE ? shown(window.file()) : std::string()},
        {"files_work", work_line(window)},
    };
}

void show_map_files(rmlui::UI& ui, const MapFilesWindow& window) {
    for (const auto& [name, value] : map_files_values(window)) {
        if (const auto set = ui.set_value(MAP_EDITOR_MODEL, name, value); !set) {
            spdlog::error("the Map editor can't show {}: {}", name, set.error());
        }
    }
}

std::optional<MapFilesAction> map_files_action(std::string_view action) {
    for (const NamedAsk& plain : PLAIN_ASKS) {
        if (action == plain.action) {
            return MapFilesAction{.ask = plain.ask, .row = 0, .typed = std::nullopt};
        }
    }

    if (action == SAVE_ACTION) {
        return MapFilesAction{.ask = MapFilesAsk::SAVE, .row = 0, .typed = std::nullopt};
    }

    if (action.starts_with(SAVE_TYPED_ACTION)) {
        return MapFilesAction{
            .ask = MapFilesAsk::SAVE, .row = 0, .typed = std::string(action.substr(SAVE_TYPED_ACTION.size()))};
    }

    if (action.starts_with(NAME_ACTION)) {
        return MapFilesAction{
            .ask = MapFilesAsk::NAME, .row = 0, .typed = std::string(action.substr(NAME_ACTION.size()))};
    }

    if (action.starts_with(ROW_ACTION)) {
        // The row's id and its action carry the same number.
        if (const auto row = saved_map_row(std::format("{}{}", ROW_ID, action.substr(ROW_ACTION.size())))) {
            return MapFilesAction{.ask = MapFilesAsk::ROW, .row = *row, .typed = std::nullopt};
        }
    }

    return std::nullopt;
}

}  // namespace wh::app
