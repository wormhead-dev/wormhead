// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/game/maps/match_map.hh>
#include <wh/utils/background.hh>

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace wh::app {

// The match's map, built from its seed on a thread of its own, since
// building a map takes frames. The map built last is kept, so Match setup
// shown again costs nothing, and beside it the map asked to be kept: the
// match's, while the Map editor builds its own.
class MatchMaps {
public:
    // The map `source` names, on the folder `game_folder`'s theme files, is
    // the one wanted now: built next, unless it is built. The map `kept`
    // names, if it is built, stays built beside it.
    void want(const game::MatchMapSource& source, const std::filesystem::path& game_folder,
              const std::optional<game::MatchMapSource>& kept = std::nullopt);
    // What was built of the map wanted: the map, or why it can't be; nullptr
    // while it isn't built yet.
    [[nodiscard]] const std::expected<game::MatchMap, std::string>* built() const;
    // What was built of the map kept, as built() is of the map wanted.
    [[nodiscard]] const std::expected<game::MatchMap, std::string>* kept() const;
    // Takes the build that finished, if one did, and starts the one wanted
    // next. Whether the map wanted was built just now.
    [[nodiscard]] bool follow();

private:
    struct Wanted {
        game::MatchMapSource source;
        std::filesystem::path game_folder;

        bool operator==(const Wanted&) const = default;
    };

    struct Built {
        Wanted map;
        std::expected<game::MatchMap, std::string> result;
    };

    struct Building {
        Wanted map;
        utils::Background<std::expected<game::MatchMap, std::string>> result;
    };

    // Starts building the map wanted, unless it is built or a build is
    // going.
    void start_wanted();
    // Keeps `map` as the map built last, and of the others only the map
    // kept.
    void keep_built(Built&& map);
    [[nodiscard]] const std::expected<game::MatchMap, std::string>* built_of(const std::optional<Wanted>& map) const;

    std::optional<Wanted> wanted_;
    std::optional<Wanted> kept_;
    // At most two: the map built last, and the map kept.
    std::vector<Built> built_;
    std::optional<Building> building_;
};

}  // namespace wh::app
