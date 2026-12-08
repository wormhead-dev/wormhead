// SPDX-License-Identifier: GPL-3.0-or-later
// An offline match between its rounds, as WA's offline screen keeps it.
#pragma once

#include <match/match_rounds.hh>

#include <wh/game/match/match.hh>
#include <wh/game/match/match_statistics.hh>
#include <wh/game/rounds/offline_round.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/rounds/recording_name.hh>

#include <cstdint>
#include <optional>

namespace wh::app {

// An offline match from its first round's start until it ends: the choices
// its rounds play, the next one's seeds in them once a round was played, the
// rounds played, the last of them, the totals its teams' statistics add once
// it is over, and the first round's recording until the second starts and
// renames it.
class OfflineMatch {
public:
    explicit OfflineMatch(game::LocalChoices&& choices);

    [[nodiscard]] const game::LocalChoices& choices() const { return choices_; }

    [[nodiscard]] std::int32_t played() const { return played_; }

    // The round played last, which the next goes on from, or which ended the
    // match: none until the first is counted.
    [[nodiscard]] const game::PlayedRound* last() const;

    // The match's totals over the rounds counted.
    [[nodiscard]] const game::MatchTotals& totals() const { return totals_; }

    // A round of the match ended as `end`, its recording saved as `saved`,
    // counted as WA's offline screen counts it: the match as Match setup
    // shows it between its rounds or over, or none for a round that didn't
    // end, which ends the match. A round the match goes on from gives the
    // next its seed.
    [[nodiscard]] std::optional<MatchRounds> count(game::OfflineRoundEnd&& end,
                                                   std::optional<game::SavedRecording>&& saved);

    // The first round's recording, as the second starts: none once taken.
    [[nodiscard]] std::optional<game::SavedRecording> take_first_recording();

private:
    game::LocalChoices choices_;
    std::int32_t played_ = 0;
    game::MatchTotals totals_;
    std::optional<game::PlayedRound> last_;
    std::optional<game::SavedRecording> first_recording_;
};

}  // namespace wh::app
