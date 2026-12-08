// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/offline_match.hh>

#include <match/match_rounds.hh>
#include <match/rounds_played.hh>

#include <wh/game/match/match.hh>
#include <wh/game/match/match_statistics.hh>
#include <wh/game/rounds/offline_round.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/rounds/recording_name.hh>
#include <wh/sim/setup/next_round.hh>

#include <spdlog/spdlog.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace wh::app {

OfflineMatch::OfflineMatch(game::LocalChoices&& choices) : choices_(std::move(choices)) {}

const game::PlayedRound* OfflineMatch::last() const { return last_ ? &*last_ : nullptr; }

std::optional<MatchRounds> OfflineMatch::count(game::OfflineRoundEnd&& end,
                                               std::optional<game::SavedRecording>&& saved) {
    if (!end.played || end.outcome == sim::setup::RoundOutcome::QUIT) {
        return std::nullopt;
    }

    if (played_ == 0) {
        first_recording_ = std::move(saved);
    }

    ++played_;
    totals_.add_round(*end.played);
    MatchRounds rounds{.played = {.count = played_,
                                  .match_over = end.outcome == sim::setup::RoundOutcome::MATCH_OVER,
                                  .winner = end.winner,
                                  .needed = scheme_wins_needed(choices_.scheme)},
                       .wins = {}};
    for (std::size_t slot = 0; slot < choices_.teams.teams().size(); ++slot) {
        const auto& team = end.played->counted.teams.at(slot);
        rounds.wins.push_back(team ? std::int32_t{team->wins} : 0);
    }

    spdlog::info("round {} of the offline match is over{}", played_,
                 rounds.played.match_over ? ", and the match with it" : "");
    if (!rounds.played.match_over) {
        choices_ = game::next_round_choices(choices_, end.rolling_seed);
    }

    last_ = std::move(end).played;
    return rounds;
}

std::optional<game::SavedRecording> OfflineMatch::take_first_recording() {
    return std::exchange(first_recording_, std::nullopt);
}

}  // namespace wh::app
