// SPDX-License-Identifier: GPL-3.0-or-later
// An online match between its rounds, as this machine plays them.
#pragma once

#include <wh/game/match/match_statistics.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/rounds/recording_name.hh>
#include <wh/protocol/lobby/round_over.hh>

#include <optional>

namespace wh::app {

// An online match from its first round on: the round played last, which the
// next goes on from, the totals its teams' statistics add once it is over,
// and the first round's recording until the second starts and renames it.
class OnlineMatch {
public:
    // A round of the match starts: a first round starts the match afresh, a
    // next round goes on from the last. The round it goes on from: none for
    // a first round, or after a round the match didn't go on from.
    [[nodiscard]] std::optional<game::PlayedRound> start_round(bool next_round);

    // The first round's recording, as the second starts: none once taken.
    [[nodiscard]] std::optional<game::SavedRecording> take_first_recording();

    // A round's recording saved as `saved`: kept if it is the first round's,
    // which the second's start renames.
    void keep_recording(std::optional<game::SavedRecording>&& saved);

    // A round of the match ended as `over`, `played` the round counted:
    // added to the totals, and kept if the match goes on from it. A round
    // that didn't end counts nothing. The round, once it ended the match:
    // its teams' statistics are counted on it, with the totals.
    [[nodiscard]] std::optional<game::PlayedRound> count(const protocol::lobby::RoundOver& over,
                                                         std::optional<game::PlayedRound>&& played);

    // The match's totals over the rounds counted.
    [[nodiscard]] const game::MatchTotals& totals() const { return totals_; }

private:
    std::optional<game::PlayedRound> last_;
    game::MatchTotals totals_;
    std::optional<game::SavedRecording> first_recording_;
};

}  // namespace wh::app
