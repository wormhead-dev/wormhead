// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/match/match_statistics.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/team_choice.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace wh::game {

namespace {

// The game compares this many bytes of a name (strncmp).
constexpr std::size_t NAME_BYTES = 16;

// A name's bytes as strncmp reads them: up to its first NUL, NAME_BYTES at
// most.
std::span<const std::uint8_t> compared(std::span<const std::uint8_t> name) {
    const std::span<const std::uint8_t> head = name.first(std::min(name.size(), NAME_BYTES));
    return {head.begin(), std::ranges::find(head, std::uint8_t{0})};
}

std::span<const std::uint8_t> name_bytes(const sim::setup::TeamChoice::Name& name) {
    return std::visit([](const auto& bytes) { return std::span<const std::uint8_t>(bytes); }, name);
}

// The first match team in use with `name`: its slot (the game searches the
// match totals' names, set from the match's teams).
std::optional<std::size_t> slot_named(const sim::setup::MatchRequest& request, std::span<const std::uint8_t> name) {
    for (std::size_t slot = 0; slot < request.teams.size(); ++slot) {
        const auto& team = request.teams.at(slot);
        if (team && std::ranges::equal(compared(name_bytes(team->name)), compared(name))) {
            return slot;
        }
    }

    return std::nullopt;
}

void add_to(assets::TeamStat& stat, std::uint32_t figure) { stat.multiplayer += figure; }

}  // namespace

void MatchTotals::add_round(const PlayedRound& round) {
    const auto& roster = round.launched.settings.roster;
    for (std::size_t team = 0; team < round.results.teams.size() && team < roster.size(); ++team) {
        const std::optional<std::size_t> slot = slot_named(round.counted, roster.at(team).name);
        if (!slot) {
            continue;
        }

        TeamTotals& row = teams_.at(*slot);
        for (const sim::WormResults& worm : round.results.teams.at(team).worms) {
            row.kills += worm.kills;
            row.allies_killed += worm.allies_killed;
        }
    }
}

void count_match_statistics(std::span<assets::Team> store, const sim::setup::MatchRequest& counted,
                            std::int8_t wins_needed, const MatchTotals& totals) {
    for (const auto& team : counted.teams) {
        const bool this_machine =
            team && (team->player == static_cast<std::int8_t>(counted.local_slot) || team->player < 0);
        if (!this_machine || team->store_index < 0 || static_cast<std::size_t>(team->store_index) >= store.size()) {
            continue;
        }

        auto& statistics = store[static_cast<std::size_t>(team->store_index)].statistics;
        const bool won = static_cast<std::int8_t>(team->wins) >= wins_needed;
        add_to(statistics.at(
                   std::to_underlying(won ? assets::TeamStatistic::GAMES_WON : assets::TeamStatistic::GAMES_LOST)),
               1);
        if (const std::optional<std::size_t> slot = slot_named(counted, name_bytes(team->name))) {
            add_to(statistics.at(std::to_underlying(assets::TeamStatistic::KILLS)), totals.team(*slot).kills);
            add_to(statistics.at(std::to_underlying(assets::TeamStatistic::KILLED)), totals.team(*slot).allies_killed);
        }
    }
}

}  // namespace wh::game
