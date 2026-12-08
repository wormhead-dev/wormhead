// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/team_store.hh>

#include <files/write_failure.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/match/match_statistics.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/teams/team_slots.hh>
#include <wh/match_setup/quick_options.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

constexpr std::string_view SAVED_TEAMS = "User\\Teams\\WG.WGT";

std::string_view error_text(assets::TeamFileError error) {
    switch (error) {
    case assets::TeamFileError::TRUNCATED_HEADER:
        return "its header is cut short";
    case assets::TeamFileError::SCRAMBLED:
        return "an older version of the game wrote it";
    case assets::TeamFileError::BAD_MAGIC:
        return "it isn't a team file";
    case assets::TeamFileError::TRUNCATED_RECORD:
    case assets::TeamFileError::TRUNCATED_CUSTOM_GRAVE:
        break;
    }

    return "a team in it is cut short";
}

}  // namespace

TeamStore::TeamStore(const std::filesystem::path& game_folder, assets::TeamFile&& file,
                     std::optional<std::vector<std::uint8_t>>&& bytes, bool can_save)
    : folder_(game_folder)
    , file_(std::move(file))
    , bytes_(std::move(bytes))
    , can_save_(can_save) {
    slots_.read(file_.teams.size());
}

std::expected<TeamStore, std::string> TeamStore::read(const std::filesystem::path& game_folder) {
    auto bytes = filesystem::GameFolder(game_folder).read(SAVED_TEAMS);
    if (!bytes) {
        return TeamStore(game_folder, assets::TeamFile(), std::nullopt, true);
    }

    auto read = assets::read_team_file(*bytes);
    if (!read) {
        return std::unexpected(std::format("{} can't be read: {}", SAVED_TEAMS, error_text(read.error().error)));
    }

    const bool can_save = read->warnings.empty();
    return TeamStore(game_folder, std::move(read->file), std::move(*bytes), can_save);
}

void TeamStore::hold(std::size_t place, const assets::Team& team) {
    if (place < file_.teams.size()) {
        file_.teams[place] = team;
    }
}

std::expected<void, std::string> TeamStore::save(std::size_t place, const assets::Team& team) {
    if (place >= file_.teams.size()) {
        return std::unexpected(std::format("{} has no team there", SAVED_TEAMS));
    }

    assets::TeamFile file = file_;
    file.teams[place] = team;
    return write(std::move(file), TeamSlots(slots_));
}

std::expected<void, std::string> TeamStore::add(const assets::Team& team) {
    const auto place = slots_.new_place();
    if (!place) {
        return std::unexpected(
            std::format("{} holds {} teams, the most the game keeps", SAVED_TEAMS, assets::MAX_STORED_TEAMS));
    }

    assets::TeamFile file = file_;
    file.teams.insert(file.teams.begin() + static_cast<std::ptrdiff_t>(*place), team);
    TeamSlots slots = slots_;
    slots.added();
    return write(std::move(file), std::move(slots));
}

std::expected<void, std::string> TeamStore::remove(std::size_t place) {
    if (place >= file_.teams.size()) {
        return std::unexpected(std::format("{} has no team there", SAVED_TEAMS));
    }

    assets::TeamFile file = file_;
    file.teams.erase(file.teams.begin() + static_cast<std::ptrdiff_t>(place));
    TeamSlots slots = slots_;
    slots.deleted(place);
    return write(std::move(file), std::move(slots));
}

std::expected<void, std::string> TeamStore::count_match(const PlayedRound& last, const MatchTotals& totals) {
    // Read as WA.exe compares a team's wins with it, a signed byte.
    const auto wins_needed = static_cast<std::int8_t>(
        MatchScheme(MatchScheme::CUSTOM, false, last.launched.scheme).quick_option(match_setup::QuickOption::WINS));
    // WA.exe counts into its store by slot.
    std::vector<assets::Team> store(assets::MAX_STORED_TEAMS);
    for (std::size_t place = 0; place < file_.teams.size(); ++place) {
        store.at(static_cast<std::size_t>(slots_.slot(place))) = file_.teams[place];
    }

    count_match_statistics(store, last.counted, wins_needed, totals);
    assets::TeamFile file = file_;
    for (std::size_t place = 0; place < file.teams.size(); ++place) {
        file.teams[place] = store.at(static_cast<std::size_t>(slots_.slot(place)));
    }

    return write(std::move(file), TeamSlots(slots_));
}

std::expected<void, std::string> TeamStore::write(assets::TeamFile&& file, TeamSlots&& slots) {
    // The game would drop them as it saves; this save leaves the file be.
    if (!can_save_) {
        return std::unexpected(std::format("{} holds more than the game keeps as it saves", SAVED_TEAMS));
    }

    if (!bytes_) {
        return std::unexpected(std::format("{} isn't there", SAVED_TEAMS));
    }

    const filesystem::GameFolder folder(folder_);
    if (folder.read(SAVED_TEAMS) != bytes_) {
        stale_ = true;
        return std::unexpected(std::format("{} changed since it was read", SAVED_TEAMS));
    }

    auto written = assets::write_team_file(file);
    if (!written) {
        return std::unexpected(std::format("{} can't be written", SAVED_TEAMS));
    }

    if (const auto replaced = folder.replace(SAVED_TEAMS, *written); !replaced) {
        return std::unexpected(write_failure(SAVED_TEAMS, "written", replaced.error()));
    }

    file_ = std::move(file);
    slots_ = std::move(slots);
    bytes_ = std::move(*written);
    return {};
}

}  // namespace wh::game
