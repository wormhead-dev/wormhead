// SPDX-License-Identifier: GPL-3.0-or-later
#include <online/online_match.hh>

#include <wh/game/match/match_statistics.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/rounds/recording_name.hh>
#include <wh/protocol/lobby/round_over.hh>

#include <optional>
#include <utility>

namespace wh::app {

std::optional<game::PlayedRound> OnlineMatch::start_round(bool next_round) {
    std::optional<game::PlayedRound> before = std::exchange(last_, std::nullopt);
    if (!next_round) {
        before.reset();
        first_recording_.reset();
        totals_ = game::MatchTotals();
    }

    return before;
}

std::optional<game::SavedRecording> OnlineMatch::take_first_recording() {
    return std::exchange(first_recording_, std::nullopt);
}

void OnlineMatch::keep_recording(std::optional<game::SavedRecording>&& saved) {
    if (saved && saved->first_round_name) {
        first_recording_ = std::move(saved);
    }
}

std::optional<game::PlayedRound> OnlineMatch::count(const protocol::lobby::RoundOver& over,
                                                    std::optional<game::PlayedRound>&& played) {
    last_.reset();
    if (!played || over.end == protocol::lobby::RoundEnd::UNFINISHED) {
        return std::nullopt;
    }

    totals_.add_round(*played);
    // The end screen of the match's last round, the host's or a guest's, adds
    // to this machine's teams' statistics as it opens.
    if (over.end == protocol::lobby::RoundEnd::MATCH_OVER) {
        return std::move(played);
    }

    last_ = std::move(played);
    return std::nullopt;
}

}  // namespace wh::app
