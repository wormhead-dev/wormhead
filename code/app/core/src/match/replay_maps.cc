// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/replay_maps.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/game/replays/replay_map.hh>
#include <wh/utils/utf8.hh>

#include <spdlog/spdlog.h>

#include <exception>
#include <filesystem>
#include <optional>
#include <system_error>
#include <utility>

namespace wh::app {

namespace {

// The map of `file`, none when it can't be built, whatever went wrong: a
// read that throws gives no map, and the next ones are read all the same.
std::optional<game::MapPicture> read_map(const std::filesystem::path& file, const std::filesystem::path& folder,
                                         const assets::BuiltinSchemes& builtins) {
    try {
        return game::read_replay_map(file, folder, builtins);
    } catch (const std::exception& error) {
        spdlog::warn("the map of {} isn't read: {}", utils::utf8_text(file.filename()), error.what());
        return std::nullopt;
    }
}

}  // namespace

void ReplayMaps::want(const std::filesystem::path& file, const std::filesystem::path& game_folder,
                      const assets::BuiltinSchemes& builtins) {
    if (game_folder != game_folder_) {
        clear();
    }

    wanted_ = file;
    game_folder_ = game_folder;
    builtins_ = builtins;
    start_wanted();
}

void ReplayMaps::want_none() { wanted_.reset(); }

const std::optional<game::MapPicture>* ReplayMaps::read(const std::filesystem::path& file) const {
    const auto found = kept_.find(file);
    return found == kept_.end() ? nullptr : &found->second;
}

const std::optional<game::MapPicture>* ReplayMaps::follow() {
    if (!reading_ || !reading_->picture.done()) {
        return nullptr;
    }

    Reading finished = std::move(*reading_);
    reading_.reset();
    const bool dropped = std::exchange(reading_dropped_, false);
    if (!dropped && !kept_.contains(finished.file)) {
        keep(finished.file, finished.picture.take());
    }

    // The map wanted is the one read: kept, so there is none to start.
    if (!dropped && wanted_ == finished.file) {
        return read(finished.file);
    }

    // The map wanted next may have no thread to read it, and so no map now.
    return start_wanted() && wanted_ ? read(*wanted_) : nullptr;
}

void ReplayMaps::clear() {
    kept_.clear();
    order_.clear();
    wanted_.reset();
    reading_dropped_ = reading_.has_value();
}

bool ReplayMaps::start_wanted() {
    if (reading_ || !wanted_ || kept_.contains(*wanted_)) {
        return false;
    }

    try {
        reading_.emplace(*wanted_, utils::Background<std::optional<game::MapPicture>>(
                                       [file = *wanted_, folder = game_folder_, builtins = builtins_.value()] {
                                           return read_map(file, folder, builtins);
                                       }));
    } catch (const std::system_error& error) {
        // Without a thread for it, the map isn't read: the card shows none.
        spdlog::warn("the map of {} isn't read: {}", utils::utf8_text(wanted_->filename()), error.what());
        keep(*wanted_, std::nullopt);
        return true;
    }

    return false;
}

void ReplayMaps::keep(const std::filesystem::path& file, std::optional<game::MapPicture>&& picture) {
    if (order_.size() == MOST_KEPT) {
        kept_.erase(order_.front());
        order_.pop_front();
    }

    kept_.emplace(file, std::move(picture));
    order_.push_back(file);
}

}  // namespace wh::app
