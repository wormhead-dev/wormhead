// SPDX-License-Identifier: GPL-3.0-or-later
// The .WAgame of a round this machine plays, to be saved once it is over.
#pragma once

#include <wh/filesystem/game_folder.hh>
#include <wh/game/rounds/recording_name.hh>
#include <wh/sim/command.hh>
#include <wh/sim/setup/match_request.hh>

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace wh::game {

// What WA.exe writes as a round starts: the round's set-up, its map block (a
// map of WA's list by its name and seed, else data\current.thm as it is), when
// it started, its kind and how many rounds of the match came before it. The
// engine's record stream adds the round's commands.
class RoundLog {
public:
    struct Round {
        sim::setup::MatchRequest request;
        std::vector<std::uint8_t> map_block;
        // The match's WORMHEAD rules block, as it was set up with it; the
        // recording holds it when the request has rules from it.
        std::vector<std::uint8_t> wormhead_rules;
        // In seconds since 1970 in UTC.
        std::int64_t started = 0;
        RecordingKind kind = RecordingKind::OFFLINE;
        // The match's rounds before this one.
        std::int32_t before = 0;
    };

    explicit RoundLog(Round&& round) : round_(std::move(round)) {}

    // The recording of the round, its commands `recorded`, saved in the
    // User\Games of `folder` under the name WA gives it, in place of a file
    // of that name: its names, or why not.
    [[nodiscard]] std::expected<SavedRecording, std::string> save(const filesystem::GameFolder& folder,
                                                                  std::span<const sim::Command> recorded) const;

private:
    // Who the name lists: offline the teams, in the order they play;
    // online the players, in the lobby's order, this machine's with "@"
    // before it.
    [[nodiscard]] std::vector<std::vector<std::uint8_t>> participants() const;

    Round round_;
};

}  // namespace wh::game
