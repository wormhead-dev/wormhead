// SPDX-License-Identifier: GPL-3.0-or-later
// What the front end does with a round's results: the offline screen once
// the match returns, after the first round and after the others, and, when
// the player starts the next round, its launch with the network off. The
// host screen's online rounds count and carry the same way. Not WA.exe's
// here: the missions' and the training's ends, out of scope; the
// team store's statistics (the teams' refresh after the match and
// the team statistics), which only the front end's screens read; an image
// landscape's new seed, which the screen picks from the machine's random bytes
// (the map seed's pick,; wh::match_setup::named_map_seed) into the next
// request's map seed and rolling seed; and teams the store lacks ("Failed to
// find team in stats", the game's message box): every team is the store's.
#pragma once

#include <wh/sim/match/round_results.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/setup/setup_stop.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>

namespace wh::sim::setup {

// Where the front end goes.
enum class RoundOutcome : std::uint8_t {
    QUIT,        // 18, the main menu: the round did not end (end state 0 or 1)
    NEXT_ROUND,  // 22: the offline screen, to start the next round
    MATCH_OVER,  // 23
};

struct CountedRound {
    RoundOutcome outcome = RoundOutcome::QUIT;
    // The request played with the round counted: one more win for every
    // team of the winner's alliance, when the round has a winner that counts.
    MatchRequest request;

    friend bool operator==(const CountedRound&, const CountedRound&) = default;
};

// After the match returns: a round that ended either ends the match at once
// (SettingsBlock::launch_flags[1], the scheme asks for no wins) or counts its winner, and the match is
// over once the winner has the scheme's number of wins. `played` is the
// round's request, `launched` its pre-match as the land left it
// (finish_settings). A winner is the top team of the standings, from 1, of a
// round that ended (not in end states 0, 1, 2 and 6 to 9). With the snapshot
// rule (below logic version 132) a round shorter than 2 seconds, or whose
// turn was, has none; one shorter than 15 seconds, or whose turn was shorter
// than 5, takes its winner from a table by the snapshot layout: stops as
// UNPORTED unless the layout is 0, which has no entry and ends the match
// only when the scheme asks for no wins.
[[nodiscard]] std::expected<CountedRound, SetupStop> count_round(const MatchRequest& played, const PreMatch& launched,
                                                                 const RoundResults& results);

// The local-game test (misnamed): the roster index of the round's winner, from 0,
// which the online screens after a round report to the host
// (docs/design/lobby/after-the-round.md): the top team of the standings of a
// round that ended (not in end states 0, 1, 2 and 6 to 9); with the snapshot
// rule none for a round shorter than 15 seconds, or whose turn was shorter
// than 5.
[[nodiscard]] std::optional<std::size_t> round_winner(const RoundResults& results);

// The next round's launch: the request the recording's writer writes for it.
// `counted` is count_round's request, `launched` and `results` the round
// just played's. Its earlier games are the played one's plus one (as
// the alliances' weapon rows left them); the lead alliance and each
// alliance's opening team move on by one; with stockpiling, every alliance
// with a team that is not passive carries its weapons as the round left
// them; the scheme is the active one as the played round's expansion left
// it, team weapons stored; the rolling seed is the one the played round's
// pre-match rolled on to; the worm select travels below logic version 2.
[[nodiscard]] MatchRequest next_round_request(const MatchRequest& counted, const PreMatch& launched,
                                              const RoundResults& results);

// The same over `roster`, the request the lobby's tables give at the next
// launch: players may have left since the round, their teams with them.
// the match's teams and scheme setup takes the player rows, local row and team
// selectors in use then, so the next round's players and teams are `roster`'s
// as they are. A selector holds its team's wins (byte 0x02), which counts
// after every round as count_round counts `counted`'s. The alliances are
// those teams' own, numbered again by first appearance: the lead alliance and
// each alliance's opening team move on by one from the played round's numbers
// and wrap against the alliances and teams left, which WA.exe does not match
// up again. A stockpile follows its team's name: each alliance carries the
// weapons the round left the alliance of its first team that played it and is
// not passive. A team the round did not play carries none, where WA.exe reads
// the team store (above); a lobby that takes no team between rounds never has
// one.
[[nodiscard]] MatchRequest next_round_request(const MatchRequest& counted, const PreMatch& launched,
                                              const RoundResults& results, const MatchRequest& roster);

}  // namespace wh::sim::setup
