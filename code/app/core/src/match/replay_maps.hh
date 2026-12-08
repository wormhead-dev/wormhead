// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/game/replays/replay_map.hh>
#include <wh/utils/background.hh>

#include <cstddef>
#include <deque>
#include <filesystem>
#include <map>
#include <optional>

namespace wh::app {

// The pictures of the maps of the recordings the Replays page lit, read one
// at a time on a thread of their own, since building a map takes frames.
// The last ones read are kept, while the game folder stays the same, so going
// back to a row costs nothing, on a visit to the page or the next: WA writes
// a recording once, under a name of its own.
class ReplayMaps {
public:
    // The map of `file`, on the folder `game_folder`'s theme files and its
    // built-in schemes, `builtins`, is the one wanted now: read next, unless
    // it was read already. Another game folder than the last one forgets
    // every map, read on the old one's themes.
    void want(const std::filesystem::path& file, const std::filesystem::path& game_folder,
              const assets::BuiltinSchemes& builtins);
    // No map is wanted: none is read after the one going, if one is.
    void want_none();
    // What was read of `file`'s map, a picture or none when it can't be
    // built; nullptr while it isn't read yet.
    [[nodiscard]] const std::optional<game::MapPicture>* read(const std::filesystem::path& file) const;
    // Takes the read that finished, if one did, and starts the one wanted
    // next. What was read of the map wanted, when that read just finished,
    // or no map when the next read has no thread to run on.
    [[nodiscard]] const std::optional<game::MapPicture>* follow();

private:
    struct Reading {
        std::filesystem::path file;
        utils::Background<std::optional<game::MapPicture>> picture;
    };

    // Forgets every map, and the one wanted; a read still going is dropped
    // when it finishes.
    void clear();
    // Starts reading the map wanted, unless it is kept or a read is going.
    // Whether it was kept as none at once, with no thread to read it.
    bool start_wanted();
    // Keeps `picture` as `file`'s map, forgetting the oldest kept when there
    // are as many as are kept.
    void keep(const std::filesystem::path& file, std::optional<game::MapPicture>&& picture);

    // A picture is 300 KB.
    static constexpr std::size_t MOST_KEPT = 16;

    std::map<std::filesystem::path, std::optional<game::MapPicture>> kept_;
    // The files kept, oldest first.
    std::deque<std::filesystem::path> order_;
    std::optional<std::filesystem::path> wanted_;
    std::filesystem::path game_folder_;
    // The built-ins of game_folder_.
    std::optional<assets::BuiltinSchemes> builtins_;
    std::optional<Reading> reading_;
    // The read going was started before the last clear.
    bool reading_dropped_ = false;
};

}  // namespace wh::app
