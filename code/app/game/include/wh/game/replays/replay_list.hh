// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace wh::game {

// A recording in the game's folder, as its file's name tells of it. WA
// names a recording by when the match started, its kind in brackets and who
// played: "2026-07-03 22.34.53 [Offline] 2-UP, 3-UP.WAgame".
struct ReplayEntry {
    std::filesystem::path file;
    // "2026-07-03 22:34"; empty for a name that isn't one of WA's.
    std::string date;
    // What the name has in brackets, such as "Offline"; empty without.
    std::string kind;
    // Who played, as WA wrote them; the whole name when it isn't one of WA's.
    std::string title;
    // Whether it's too old to play, once its logic version is read
    // (read_logic_version); the name doesn't tell.
    bool too_old = false;

    friend bool operator==(const ReplayEntry&, const ReplayEntry&) = default;
};

// The .WAgame files in `game_folder`'s User\Games: the ones WA named, the
// newest first, then the others by name. None when the folder isn't there.
[[nodiscard]] std::vector<ReplayEntry> list_replays(const std::filesystem::path& game_folder);

}  // namespace wh::game
