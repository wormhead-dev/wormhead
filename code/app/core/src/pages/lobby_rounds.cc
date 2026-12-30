// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/lobby_rounds.hh>

#include <match/rounds_played.hh>
#include <pages/round_banner.hh>

#include <wh/game/schemes/match_scheme.hh>
#include <wh/rmlui/page_values.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wh::app {

namespace {

using wormnet::LobbyPlayer;
using wormnet::LobbyTeamRow;

// The rounds as the banner and the pips read them.
RoundsPlayed rounds_played(const LobbyShown& shown, const LobbyRounds& rounds) {
    return {.count = rounds.played.count,
            .match_over = rounds.match_over,
            .winner = rounds.played.last.winner_alliance,
            .needed = wins_needed(shown)};
}

RoundTeam round_team(const LobbyTeamRow& team) {
    return {.name = team.name, .owner = team.owner, .colour = team.colour, .wins = team.wins};
}

std::vector<RoundTeam> round_teams(std::span<const LobbyTeamRow> teams) {
    std::vector<RoundTeam> rows;
    std::ranges::transform(teams, std::back_inserter(rows), round_team);
    return rows;
}

std::string_view lock_line(const LobbyRounds& rounds) {
    return rounds.match_over ? "Teams, scheme and map open again in the lobby."
                             : "Teams, scheme and map stay as they are until the match is over.";
}

// The window that asks before leaving between rounds: the host's leave
// closes the game for everyone, a joined player's takes it out alone.
struct LeaveWords {
    std::string title;
    std::string line;
    std::string text;
};

LeaveWords leave_words(const LobbyShown& shown, const LobbyRounds& rounds) {
    if (std::holds_alternative<LobbyHosting>(shown.side)) {
        return {.title = "Close the game?",
                .line = rounds.match_over ? "Every player leaves the game."
                                          : "The match ends here, and every player leaves the game.",
                .text = "CLOSE THE GAME"};
    }

    return {
        .title = "Leave the game?",
        .line = rounds.match_over ? "The others go back to the lobby without you." : "The match plays on without you.",
        .text = "LEAVE THE GAME"};
}

// The players not back from the round.
std::vector<std::string> coming_back(std::span<const LobbyPlayer> players) {
    std::vector<std::string> names;
    for (const LobbyPlayer& player : players) {
        if (!player.back) {
            names.push_back(player.nick);
        }
    }

    return names;
}

// Which of the joined players are ready, and which not: "Ewa is ready, Zoe
// isn't", "Ewa and Zoe aren't ready yet".
std::string readiness(std::span<const LobbyPlayer> players) {
    std::vector<std::string> ready;
    std::vector<std::string> not_ready;
    for (const LobbyPlayer& player : players) {
        if (!player.host) {
            (player.ready ? ready : not_ready).push_back(player.nick);
        }
    }

    if (not_ready.empty()) {
        if (ready.empty()) {
            return "Everyone is back";
        }

        // START waits for the host's own ready too.
        const bool host_ready =
            std::ranges::any_of(players, [](const LobbyPlayer& player) { return player.host && player.ready; });
        return host_ready ? std::string("Everyone is back and ready")
                          : std::string("Everyone else is ready. Ready when you are");
    }

    const std::string waiting = joined(not_ready, " and ");
    const bool one = not_ready.size() == 1;
    if (ready.empty()) {
        return std::format("Everyone is back. {} {} ready yet", waiting, one ? "isn't" : "aren't");
    }

    return std::format("Everyone is back. {} {} ready, {} {}", joined(ready, " and "), ready.size() == 1 ? "is" : "are",
                       waiting, one ? "isn't" : "aren't");
}

// Whose games are too old to go back to the lobby between rounds: "Ewa's
// game is", "Ewa's and Zoe's games are".
std::string whose_games(std::span<const std::string> nicks) {
    std::vector<std::string> owners;
    std::ranges::transform(nicks, std::back_inserter(owners), [](const std::string& nick) { return nick + "'s"; });
    return std::format("{} {}", joined(owners, " and "), owners.size() == 1 ? "game is" : "games are");
}

// The player's own row in a game joined.
const LobbyPlayer* own_row(std::span<const LobbyPlayer> players, std::string_view nick) {
    const auto own = std::ranges::find(players, nick, &LobbyPlayer::nick);
    return own == players.end() ? nullptr : &*own;
}

}  // namespace

std::int32_t wins_needed(const LobbyShown& shown) {
    if (!shown.scheme) {
        return 0;
    }

    return scheme_wins_needed(game::MatchScheme(shown.scheme->builtin, shown.scheme->modified, shown.scheme->body));
}

rmlui::PageValues rounds_values(const LobbyShown& shown) {
    if (!shown.rounds) {
        return {{"between", false},
                {"leave_title", std::string()},
                {"leave_line", std::string()},
                {"leave_text", std::string()},
                {"title", std::string("Lobby")},
                {"banner_title", std::string()},
                {"banner_line", std::string()},
                {"banner_score", std::string()},
                {"banner_score_note", std::string()},
                {"banner_colour", std::string()},
                {"banner_won", false},
                {"match_note", std::string()},
                {"lock_line", std::string()}};
    }

    const LobbyRounds& rounds = *shown.rounds;
    LeaveWords leave = leave_words(shown, rounds);
    rmlui::PageValues values{{"between", true},
                             {"leave_title", std::move(leave.title)},
                             {"leave_line", std::move(leave.line)},
                             {"leave_text", std::move(leave.text)},
                             {"lock_line", std::string(lock_line(rounds))}};
    values.merge(banner_values(rounds_played(shown, rounds), round_teams(shown.teams)));
    return values;
}

std::string wins_note(const LobbyShown& shown) { return wins_note(wins_needed(shown)); }

rmlui::PageFields place_wins(const LobbyShown& shown, const LobbyTeamRow* team) {
    if (!shown.rounds || team == nullptr) {
        return team_wins(nullptr, nullptr);
    }

    const RoundsPlayed played = rounds_played(shown, *shown.rounds);
    const RoundTeam row = round_team(*team);
    return team_wins(&played, &row);
}

PlayerChip player_chip(const LobbyPlayer& player, const LobbyShown& shown, bool everyone_back) {
    if (shown.rounds) {
        if (player.left) {
            return {.state = "Left", .chip = "left"};
        }

        if (player.lost) {
            return {.state = "Connection lost", .chip = "lost"};
        }

        if (!player.back) {
            return {.state = "Coming back", .chip = "coming"};
        }

        // Nobody's ready shows until everyone is back, nor once the match
        // is over.
        if (shown.rounds->match_over || !everyone_back) {
            return {.state = "Back", .chip = "back"};
        }
    }

    return player.ready ? PlayerChip{.state = "Ready", .chip = "ready"} : PlayerChip{.state = "Not ready", .chip = ""};
}

bool everyone_back(std::span<const LobbyPlayer> players) { return std::ranges::all_of(players, &LobbyPlayer::back); }

std::string waited_for(std::vector<std::string> nicks, bool you) {
    constexpr std::size_t MOST_NAMED = 3;
    const std::size_t others = nicks.size();
    if (others + (you ? 1 : 0) > MOST_NAMED) {
        return you ? std::format("you and {} others", others) : std::format("{} players", others);
    }

    if (you) {
        nicks.insert(nicks.begin(), "you");
    }

    return joined(nicks, " and ");
}

std::string host_rounds_line(const LobbyRounds& rounds, std::span<const LobbyPlayer> players) {
    if (std::vector<std::string> names = coming_back(players); !names.empty()) {
        return std::format("Waiting for {} to come back", waited_for(std::move(names)));
    }

    if (rounds.match_over) {
        return "Everyone is back";
    }

    if (!rounds.next_round_shows) {
        return std::format("Too few sides are left for round {}", rounds.played.count + 1);
    }

    // Who is ready still shows: a game too old to go back holds up no round.
    if (!rounds.too_old.empty()) {
        return std::format("{}. {} too old to go back to the lobby between rounds", readiness(players),
                           whose_games(rounds.too_old));
    }

    return readiness(players);
}

std::string joined_rounds_line(const LobbyShown& shown, const LobbyRounds& rounds, const LobbyJoin& join,
                               std::span<const LobbyPlayer> players) {
    if (std::vector<std::string> names = coming_back(players); !names.empty()) {
        return std::format("Waiting for {} to come back", waited_for(std::move(names)));
    }

    if (rounds.match_over) {
        return "Waiting for the host";
    }

    const std::int32_t next = rounds.played.count + 1;
    if (join.start_pending) {
        return std::format("{} started round {}. Press Ready to go", shown.host, next);
    }

    const LobbyPlayer* own = own_row(players, join.nick);
    return own != nullptr && own->ready ? std::format("Waiting for the host to start round {}", next)
                                        : std::string("Everyone is back. Ready when you are");
}

std::string host_rounds_help(const LobbyRounds& rounds) {
    if (rounds.match_over) {
        return "Takes everyone back to the lobby for a new match.";
    }

    if (!rounds.next_round_shows) {
        return std::format("Teams of one colour play as allies, and too few sides have teams left for another round.{}",
                           rounds.can_go_back ? " Back to the lobby starts a new match." : "");
    }

    return std::format("Starts round {} once everyone is back and ready.", rounds.played.count + 1);
}

std::string joined_rounds_help(const LobbyRounds& rounds, std::span<const LobbyPlayer> players) {
    if (rounds.match_over) {
        return "The host takes everyone back to the lobby for a new match.";
    }

    return everyone_back(players)
               ? std::format("Say you're ready for round {}. The host starts it.", rounds.played.count + 1)
               : std::string("Ready opens once everyone is back from the round.");
}

RoundsStart rounds_start(const LobbyRounds& rounds) {
    if (rounds.match_over) {
        return {.text = "BACK TO THE LOBBY",
                .hint = "Back to the lobby",
                .help = "Takes everyone back to the lobby for a new match, once everyone is back."};
    }

    const std::int32_t next = rounds.played.count + 1;
    return {.text = std::format("START ROUND {}", next),
            .hint = std::format("Start round {}", next),
            .help = std::format("Starts round {} once everyone is back and ready.", next)};
}

std::string back_to_lobby_help(const LobbyRounds& rounds) {
    if (rounds.can_go_back) {
        return "Ends the match here and takes everyone back to the lobby, every team's wins cleared.";
    }

    if (!rounds.too_old.empty()) {
        return std::format("{} too old to go back to the lobby between rounds: the match plays to its end.",
                           whose_games(rounds.too_old));
    }

    return "Ends the match here and takes everyone back to the lobby, once everyone is back.";
}

}  // namespace wh::app
