// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/map_files_window.hh>

#include <wh/assets/pictures/import_picture.hh>
#include <wh/assets/pictures/rgb_picture.hh>
#include <wh/game/maps/saved_maps.hh>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wh::app {

MapFilesWindow::Request MapFilesWindow::apply(const MapFilesAction& action) {
    if (work_ != Work::NONE) {
        return Request::NONE;
    }

    switch (action.ask) {
    case MapFilesAsk::LOAD:
        if (kind_) {
            return Request::NONE;
        }

        kind_ = Kind::LIST;
        return Request::LIST;
    case MapFilesAsk::SAVE_AS:
        if (kind_) {
            return Request::NONE;
        }

        kind_ = Kind::SAVE;
        asks_over_ = false;
        refused_.reset();
        return Request::NONE;
    case MapFilesAsk::IMPORT:
        if (kind_) {
            return Request::NONE;
        }

        kind_ = Kind::IMPORT;
        return Request::IMPORT_LIST;
    case MapFilesAsk::ROW:
        if (kind_ == Kind::IMPORT && action.row < rows_.size()) {
            file_ = rows_[action.row].name;
            work_ = Work::READ;
            return Request::NONE;
        }

        if (kind_ != Kind::LIST || action.row >= rows_.size()) {
            return Request::NONE;
        }

        switch (const game::SavedMapEntry& row = rows_[action.row]; row.kind) {
        case game::SavedMapKind::UP:
            if (folder_.empty()) {
                return Request::NONE;
            }

            folder_.pop_back();
            return Request::LIST;
        case game::SavedMapKind::FOLDER:
            folder_.push_back(row.name);
            return Request::LIST;
        case game::SavedMapKind::MAP:
            file_ = row.name;
            return Request::LOAD;
        }

        return Request::NONE;
    case MapFilesAsk::DELETE:
        // Only a map is deleted, as WA's list holds its folders as rows too
        // but deletes files alone.
        if (kind_ == Kind::LIST && action.row < rows_.size() && rows_[action.row].kind == game::SavedMapKind::MAP) {
            kind_ = Kind::DELETE;
            file_ = rows_[action.row].name;
        }

        return Request::NONE;
    case MapFilesAsk::DELETE_FILE:
        return kind_ == Kind::DELETE ? Request::DELETE : Request::NONE;
    case MapFilesAsk::STRETCH:
    case MapFilesAsk::PLACE:
        if (kind_ != Kind::FIT) {
            return Request::NONE;
        }

        fit_ = action.ask == MapFilesAsk::STRETCH ? assets::ImportFit::STRETCH : assets::ImportFit::PLACE;
        work_ = Work::CUT;
        return Request::NONE;
    case MapFilesAsk::CANCEL:
        // WA.exe's question of fit has no way out: Escape centres or crops.
        if (kind_ == Kind::FIT) {
            fit_ = assets::ImportFit::PLACE;
            work_ = Work::CUT;
            return Request::NONE;
        }

        // The question goes back to the list; the lists and the name close.
        kind_ = kind_ == Kind::DELETE ? std::optional(Kind::LIST) : std::nullopt;
        return Request::NONE;
    case MapFilesAsk::NAME:
    case MapFilesAsk::SAVE:
        break;
    }

    if (kind_ != Kind::SAVE) {
        return Request::NONE;
    }

    if (action.typed && *action.typed != typed_) {
        // Another name takes back the question and the refusal.
        typed_ = *action.typed;
        asks_over_ = false;
        refused_.reset();
    }

    if (action.ask == MapFilesAsk::NAME) {
        return Request::NONE;
    }

    auto name = game::saved_map_name(typed_);
    if (!name) {
        refused_ = name.error();
        return Request::NONE;
    }

    file_ = std::move(*name);
    return Request::SAVE;
}

void MapFilesWindow::list(std::vector<game::SavedMapEntry> rows) { rows_ = std::move(rows); }

void MapFilesWindow::ask_over() {
    if (kind_ == Kind::SAVE) {
        asks_over_ = true;
    }
}

void MapFilesWindow::done(std::string name) {
    kind_.reset();
    typed_ = std::move(name);
    asks_over_ = false;
    refused_.reset();
}

void MapFilesWindow::deleted() {
    if (kind_ == Kind::DELETE) {
        kind_ = Kind::LIST;
        // WA.exe's Delete clears the name box.
        typed_.clear();
    }
}

void MapFilesWindow::picture_read(assets::RgbPicture&& picture) {
    if (kind_ != Kind::IMPORT || work_ != Work::READ) {
        return;
    }

    fit_size_ = assets::import_size(picture);
    picture_ = std::move(picture);
    if (fit_size_ == assets::ImportSize::EXACT) {
        work_ = Work::CUT;
        return;
    }

    kind_ = Kind::FIT;
    work_ = Work::NONE;
}

void MapFilesWindow::unread() {
    if (work_ == Work::READ) {
        work_ = Work::NONE;
    }
}

void MapFilesWindow::imported() {
    if (work_ == Work::CUT) {
        kind_.reset();
        work_ = Work::NONE;
        picture_.reset();
    }
}

void MapFilesWindow::reset() { *this = MapFilesWindow(); }

}  // namespace wh::app
