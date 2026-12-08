// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/replays/replay_list.hh>

#include <wh/filesystem/game_folder.hh>
#include <wh/game/rounds/recording_name.hh>
#include <wh/ids/ascii.hh>
#include <wh/utils/utf8.hh>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

constexpr std::string_view EXTENSION = ".wagame";
// "2026-07-03 22.34.53", a digit at each 0.
constexpr std::string_view STAMP = "0000-00-00 00.00.00";
// Up to the minutes, with the time's '.' as ':'.
constexpr std::size_t DATE_LENGTH = 16;
constexpr std::size_t HOUR_MARK = 13;

bool is_recording(const std::filesystem::path& file) {
    return ids::equal_ignoring_case(utils::utf8_text(file.extension()), EXTENSION);
}

bool starts_with_stamp(std::string_view name) {
    if (name.size() < STAMP.size()) {
        return false;
    }

    for (std::size_t index = 0; index < STAMP.size(); ++index) {
        const char unit = name[index];
        const bool fits = STAMP[index] == '0' ? unit >= '0' && unit <= '9' : unit == STAMP[index];
        if (!fits) {
            return false;
        }
    }

    return true;
}

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && text.front() == ' ') {
        text.remove_prefix(1);
    }

    while (!text.empty() && text.back() == ' ') {
        text.remove_suffix(1);
    }

    return text;
}

ReplayEntry entry_of(const std::filesystem::path& file) {
    const std::string name = utils::utf8_text(file.stem());
    ReplayEntry entry{.file = file, .date = {}, .kind = {}, .title = name};
    if (!starts_with_stamp(name)) {
        return entry;
    }

    entry.date = name.substr(0, DATE_LENGTH);
    entry.date[HOUR_MARK] = ':';
    std::string_view rest = trimmed(std::string_view(name).substr(STAMP.size()));
    if (rest.starts_with('[')) {
        if (const std::size_t closed = rest.find(']'); closed != std::string_view::npos) {
            entry.kind = trimmed(rest.substr(1, closed - 1));
            rest = trimmed(rest.substr(closed + 1));
        }
    }

    entry.title = rest;
    return entry;
}

// An entry with its file's name, read once for the sort.
struct Listed {
    std::string name;
    ReplayEntry entry;
};

// WA's names first, the newest first; the others after them, by name
// whatever its case, as the game's folder is read.
bool listed_before(const Listed& left, const Listed& right) {
    const bool left_wa = !left.entry.date.empty();
    if (left_wa != !right.entry.date.empty()) {
        return left_wa;
    }

    return left_wa ? left.name > right.name : ids::less_ignoring_case(left.name, right.name);
}

}  // namespace

std::vector<ReplayEntry> list_replays(const std::filesystem::path& game_folder) {
    if (game_folder.empty()) {
        return {};
    }

    const auto folder = filesystem::GameFolder(game_folder).path_of(RECORDINGS_FOLDER, false);
    if (!folder) {
        return {};
    }

    std::vector<Listed> listed;
    std::error_code error;
    for (std::filesystem::directory_iterator file(*folder, error), end; !error && file != end; file.increment(error)) {
        std::error_code unreadable;
        if (file->is_regular_file(unreadable) && is_recording(file->path())) {
            listed.push_back({.name = utils::utf8_text(file->path().filename()), .entry = entry_of(file->path())});
        }
    }

    std::ranges::sort(listed, listed_before);
    std::vector<ReplayEntry> entries;
    entries.reserve(listed.size());
    for (Listed& each : listed) {
        entries.push_back(std::move(each.entry));
    }

    return entries;
}

}  // namespace wh::game
