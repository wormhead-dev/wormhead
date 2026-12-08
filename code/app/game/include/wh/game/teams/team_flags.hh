// SPDX-License-Identifier: GPL-3.0-or-later
// The flags WA.exe's Team editor lists, which a saved team's flag is looked up
// in as the editor opens, and the files their pictures are read from as it
// saves.
#pragma once

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

// The flag a team takes when the game's language names no country: a new
// team's, and a saved team's whose own the editor doesn't list.
inline constexpr std::string_view DEFAULT_FLAG = "United Kingdom";
// The flags past which the editor's scan of a folder stops, counting both
// folders'.
inline constexpr std::size_t MOST_FLAGS = 150;
// The most bytes a listed flag's name has, less ".bmp".
inline constexpr std::size_t MOST_FLAG_NAME = 32;

// A flag the editor lists: its file's name less ".bmp", in the case the
// folder's listing gives it, and whether it is in User\Flags\Default, which
// the team record keeps as its flag's location byte, or in User\Flags.
struct ListedFlag {
    std::string name;
    bool built_in = false;

    bool operator==(const ListedFlag&) const = default;
};

// The flags: the *.bmp files in User\Flags\Default, then those in
// User\Flags, each folder's in order ignoring case, whose names less ".bmp"
// are MOST_FLAG_NAME bytes or fewer and that read as a flag's picture,
// exactly 20 x 17. Each folder's scan stops after a file once MOST_FLAGS
// are listed, so the second folder's first file is tried even then.
[[nodiscard]] std::vector<ListedFlag> flags(const filesystem::GameFolder& folder);

// The file of `team`'s flag, as the editor's save reads it:
// User\Flags\Default\<name>.bmp for a location byte that isn't zero, else
// User\Flags\<name>.bmp.
[[nodiscard]] std::string flag_file(const assets::Team& team);

}  // namespace wh::game
