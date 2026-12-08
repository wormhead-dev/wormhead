// SPDX-License-Identifier: GPL-3.0-or-later
// wh::app::MapFilesWindow -- the Map editor's window over its panels that
// lists the player's saved maps to load or delete one, or saves the map
// edited as one, as WA's editor's Load, Delete and Save do; or lists the
// pictures to import and asks how to fit one, as its Import does.
#pragma once

#include <wh/assets/pictures/import_picture.hh>
#include <wh/assets/pictures/rgb_picture.hh>
#include <wh/game/files/file_name.hh>
#include <wh/game/maps/saved_maps.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::app {

// What one of the window's controls, or the editor's two rows, asks for.
enum class MapFilesAsk : std::uint8_t {
    LOAD,         // open the list of saved maps
    SAVE_AS,      // open the window to save
    ROW,          // A on a row of the list: open its folder, or load its map
    DELETE,       // X on a row of the list: ask to delete its map
    NAME,         // the name, as it is typed
    SAVE,         // SAVE, or Enter in the name's box
    DELETE_FILE,  // DELETE in the question
    CANCEL,
    IMPORT,   // open the list of pictures to import
    STRETCH,  // STRETCH or SHRINK in the question of fit
    PLACE,    // CENTRE or CROP in it
};

struct MapFilesAction {
    MapFilesAsk ask = MapFilesAsk::CANCEL;
    // The row, for ROW and DELETE.
    std::size_t row = 0;
    // The name in the box, for NAME and an Enter's SAVE.
    std::optional<std::string> typed;

    bool operator==(const MapFilesAction&) const = default;
};

class MapFilesWindow {
public:
    enum class Kind : std::uint8_t {
        LIST,    // the saved maps in a folder
        SAVE,    // the name to save the map as
        DELETE,  // whether to delete a map
        IMPORT,  // the pictures in User\Import
        FIT,     // how to fit a picture of another size than a map's
    };

    // What the window asks the app for.
    enum class Request : std::uint8_t {
        NONE,
        LIST,    // the rows of folder() (list)
        LOAD,    // the map file() in folder()
        SAVE,    // the map edited saved as file(), over a file of that name with asks_over()
        DELETE,  // the file file() in folder() taken away (deleted)
        IMPORT_LIST,  // the pictures in User\Import (list)
    };

    // The work an Import waits on, which the app does once a frame has shown
    // that it is under way, as WA.exe's Import shows a line while it works.
    enum class Work : std::uint8_t {
        NONE,
        READ,  // the picture file() read (picture_read, or unread)
        CUT,   // picture() fitted as fit(), its colours cut, and imported (imported)
    };

    // None while the window doesn't show.
    [[nodiscard]] std::optional<Kind> kind() const { return kind_; }

    // The folder the list shows, by its names from the top of SavedLevels.
    [[nodiscard]] std::span<const std::string> folder() const { return folder_; }

    [[nodiscard]] std::span<const game::SavedMapEntry> rows() const { return rows_; }

    // The map asked for: a file's whole name in folder() for LOAD and
    // DELETE, the name saved_map_name took for SAVE; the picture's whole
    // name for the work READ.
    [[nodiscard]] const std::string& file() const { return file_; }

    // The name in the box, in UTF-8.
    [[nodiscard]] const std::string& typed() const { return typed_; }

    // The name is saved already: SAVE again saves over it.
    [[nodiscard]] bool asks_over() const { return asks_over_; }

    // Why the name typed can't be a map's, since SAVE was pressed.
    [[nodiscard]] std::optional<game::FileNameError> refused() const { return refused_; }

    // How the picture asked about compares with a map, for FIT.
    [[nodiscard]] assets::ImportSize fit_size() const { return fit_size_; }

    // How the player fits it, for CUT: back is CENTRE or CROP, as Escape
    // is in WA.exe's question (dialog 300).
    [[nodiscard]] assets::ImportFit fit() const { return fit_; }

    // While it is any but NONE, the window takes no action.
    [[nodiscard]] Work work() const { return work_; }

    // The picture read, while the window asks how to fit it and while it is
    // cut.
    [[nodiscard]] const std::optional<assets::RgbPicture>& picture() const { return picture_; }

    [[nodiscard]] Request apply(const MapFilesAction& action);

    // The rows of folder(), or of User\Import, as the app listed them.
    void list(std::vector<game::SavedMapEntry> rows);
    // The name asked is saved already: the window asks whether to save over
    // it, as WA's Save does.
    void ask_over();
    // The map asked for was loaded, as `name` in UTF-8, or saved: the window
    // closes, and the box keeps the name for the next Save, as WA's does.
    void done(std::string name);
    // The file asked was deleted, or couldn't be: back to the list, and the
    // name box empty, as WA.exe's Delete empties it.
    void deleted();
    // The picture asked for was read. One of a map's size is cut as it is;
    // of another, the window asks how to fit it, as WA.exe's Import does.
    void picture_read(assets::RgbPicture&& picture);
    // The picture asked for wasn't read: back to the list.
    void unread();
    // The picture was imported: the window closes.
    void imported();
    // The editor closed: the list starts at the top again.
    void reset();

    bool operator==(const MapFilesWindow&) const = default;

private:
    std::optional<Kind> kind_;
    std::vector<std::string> folder_;
    std::vector<game::SavedMapEntry> rows_;
    std::string file_;
    std::string typed_;
    bool asks_over_ = false;
    std::optional<game::FileNameError> refused_;
    assets::ImportSize fit_size_ = assets::ImportSize::EXACT;
    assets::ImportFit fit_ = assets::ImportFit::STRETCH;
    Work work_ = Work::NONE;
    std::optional<assets::RgbPicture> picture_;
};

}  // namespace wh::app
