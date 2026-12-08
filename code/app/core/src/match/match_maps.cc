// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/match_maps.hh>

#include <wh/game/maps/match_map.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <exception>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

// The map of `source`, or why not, whatever went wrong: a build that throws
// gives no map.
std::expected<game::MatchMap, std::string> build_map(const game::MatchMapSource& source,
                                                     const std::filesystem::path& folder) {
    try {
        return game::build_match_map(source, folder);
    } catch (const std::exception& error) {
        return std::unexpected(std::string(error.what()));
    }
}

}  // namespace

void MatchMaps::want(const game::MatchMapSource& source, const std::filesystem::path& game_folder,
                     const std::optional<game::MatchMapSource>& kept) {
    wanted_ = Wanted{.source = source, .game_folder = game_folder};
    kept_ = kept.transform(
        [&game_folder](const game::MatchMapSource& map) { return Wanted{.source = map, .game_folder = game_folder}; });
    start_wanted();
}

const std::expected<game::MatchMap, std::string>* MatchMaps::built() const { return built_of(wanted_); }

const std::expected<game::MatchMap, std::string>* MatchMaps::kept() const { return built_of(kept_); }

const std::expected<game::MatchMap, std::string>* MatchMaps::built_of(const std::optional<Wanted>& map) const {
    const auto found = std::ranges::find_if(built_, [&map](const Built& built) { return built.map == map; });
    return found == built_.end() ? nullptr : &found->result;
}

bool MatchMaps::follow() {
    if (!building_ || !building_->result.done()) {
        return false;
    }

    Wanted map = std::move(building_->map);
    auto result = building_->result.take();
    building_.reset();
    if (!result) {
        spdlog::warn("the match's map isn't built: {}", result.error());
    }

    keep_built(Built{.map = std::move(map), .result = std::move(result)});
    start_wanted();
    return built() != nullptr;
}

void MatchMaps::start_wanted() {
    if (building_ || !wanted_ || built() != nullptr) {
        return;
    }

    try {
        building_.emplace(*wanted_, utils::Background<std::expected<game::MatchMap, std::string>>(
                                        [map = *wanted_] { return build_map(map.source, map.game_folder); }));
    } catch (const std::system_error& error) {
        // Without a thread for it, the map isn't built: the page says so.
        keep_built(Built{.map = *wanted_, .result = std::unexpected(std::string(error.what()))});
    }
}

void MatchMaps::keep_built(Built&& map) {
    std::erase_if(built_, [this, &map](const Built& built) { return built.map != kept_ || built.map == map.map; });
    built_.push_back(std::move(map));
}

}  // namespace wh::app
