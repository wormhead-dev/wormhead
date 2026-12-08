// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/round_banner.hh>

#include <pages/team_texts.hh>

#include <wh/game/match/match_teams.hh>
#include <wh/rmlui/page_values.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

// The colour that won the last round, none for a draw.
std::optional<std::int32_t> winner(const RoundsPlayed& rounds) {
    return rounds.winner >= 0 ? std::optional(rounds.winner) : std::nullopt;
}

std::string colour_text(std::int32_t colour) { return std::string(colour_name(colour)); }

// The most wins of a colour's teams, which win together.
std::int32_t colour_wins(std::span<const RoundTeam> teams, std::int32_t colour) {
    std::int32_t wins = 0;
    for (const RoundTeam& team : teams) {
        if (team.colour == colour) {
            wins = std::max(wins, team.wins);
        }
    }

    return wins;
}

// The winner's teams and their owners: "Robaki and Krety, Ola's teams", or
// "Robaki and Glisty, the teams of Ola and Ewa"; offline, where teams have
// no owner, their names alone.
std::string winners_line(std::span<const RoundTeam> teams, std::int32_t colour) {
    std::vector<std::string> names;
    std::vector<std::string> owners;
    for (const RoundTeam& team : teams) {
        if (team.colour != colour) {
            continue;
        }

        names.push_back(team.name);
        if (!team.owner.empty() && !std::ranges::contains(owners, team.owner)) {
            owners.push_back(team.owner);
        }
    }

    std::string named = joined(names, " and ");
    if (owners.empty()) {
        return named;
    }

    if (owners.size() > 1) {
        return std::format("{}, the teams of {}", named, joined(owners, " and "));
    }

    return std::format("{}, {}'s {}", named, owners.front(), names.size() == 1 ? "team" : "teams");
}

// The colours with the most wins, none while no team has won.
std::vector<std::int32_t> leaders(std::span<const RoundTeam> teams) {
    std::int32_t most = 0;
    for (const RoundTeam& team : teams) {
        most = std::max(most, team.wins);
    }

    std::vector<std::int32_t> colours;
    for (const RoundTeam& team : teams) {
        if (most > 0 && team.wins == most && !std::ranges::contains(colours, team.colour)) {
            colours.push_back(team.colour);
        }
    }

    return colours;
}

// The banner's right side after a draw: who leads, as the next round goes.
std::string leaders_text(std::span<const RoundTeam> teams) {
    const std::vector<std::int32_t> colours = leaders(teams);
    if (colours.empty()) {
        return "No wins yet";
    }

    const std::string wins = wins_text(colour_wins(teams, colours.front()));
    if (colours.size() == 1) {
        return std::format("{} leads, {}", colour_text(colours.front()), wins);
    }

    std::vector<std::string> names;
    std::ranges::transform(colours, std::back_inserter(names), colour_text);
    return std::format("{} lead, {} each", joined(names, " and "), wins);
}

std::string banner_title(const RoundsPlayed& rounds) {
    const std::optional<std::int32_t> colour = winner(rounds);
    if (!colour) {
        return std::format("Round {} was a draw", rounds.count);
    }

    return rounds.match_over ? std::format("{} won the match", colour_text(*colour))
                             : std::format("{} won round {}", colour_text(*colour), rounds.count);
}

std::string banner_line(const RoundsPlayed& rounds, std::span<const RoundTeam> teams) {
    const std::optional<std::int32_t> colour = winner(rounds);
    if (!colour) {
        return rounds.match_over ? "The match is over" : "No team gets a win";
    }

    const std::string line = winners_line(teams, *colour);
    return rounds.match_over ? std::format("{}, took round {}", line, rounds.count) : line;
}

// The banner's right side: the winner's wins of those needed, or after a
// draw who leads; none when no wins are needed.
struct BannerScore {
    std::string score;
    std::string note;
};

BannerScore banner_score(const RoundsPlayed& rounds, std::span<const RoundTeam> teams) {
    if (rounds.needed == 0) {
        return {};
    }

    const std::optional<std::int32_t> colour = winner(rounds);
    if (!colour) {
        return {.score = leaders_text(teams), .note = std::format("first to {}", wins_text(rounds.needed))};
    }

    return {.score = std::format("{} of {}", colour_wins(teams, *colour), rounds.needed),
            .note = rounds.match_over ? "wins" : "wins to take the match"};
}

std::string banner_colour(const RoundsPlayed& rounds) {
    const std::optional<std::int32_t> colour = winner(rounds);
    if (!colour || *colour >= static_cast<std::int32_t>(game::TEAM_COLOURS)) {
        return {};
    }

    return std::format("team-{}", *colour);
}

std::string match_note(const RoundsPlayed& rounds) {
    if (!rounds.match_over) {
        return std::format("Round {} next", rounds.count + 1);
    }

    return rounds.count == 1 ? std::string("1 round played") : std::format("{} rounds played", rounds.count);
}

}  // namespace

std::string joined(std::span<const std::string> parts, std::string_view last) {
    std::string text;
    for (std::size_t at = 0; at < parts.size(); ++at) {
        if (at != 0) {
            text += at + 1 == parts.size() ? last : ", ";
        }
        text += parts[at];
    }

    return text;
}

std::string wins_text(std::int32_t wins) {
    if (wins == 0) {
        return "no wins";
    }

    return wins == 1 ? std::string("1 win") : std::format("{} wins", wins);
}

rmlui::PageValues banner_values(const RoundsPlayed& rounds, std::span<const RoundTeam> teams) {
    BannerScore score = banner_score(rounds, teams);
    return {{"title", rounds.match_over ? std::string("Match over") : std::format("Round {} over", rounds.count)},
            {"banner_title", banner_title(rounds)},
            {"banner_line", banner_line(rounds, teams)},
            {"banner_score", std::move(score.score)},
            {"banner_score_note", std::move(score.note)},
            {"banner_colour", banner_colour(rounds)},
            {"banner_won", winner(rounds).has_value()},
            {"match_note", match_note(rounds)}};
}

std::string wins_note(std::int32_t needed) {
    return needed == 0 ? std::string("One round") : std::format("First to {}", wins_text(needed));
}

rmlui::PageFields team_wins(const RoundsPlayed* rounds, const RoundTeam* team) {
    const bool shown = rounds != nullptr && team != nullptr;
    const std::int32_t needed = shown ? rounds->needed : 0;
    const bool pips = needed > 0 && needed <= static_cast<std::int32_t>(PIP_SLOTS);
    rmlui::PageFields fields{{"wins", shown ? wins_text(team->wins) : std::string()},
                             {"pips", pips},
                             {"winner", shown && winner(*rounds) == team->colour}};
    for (std::size_t pip = 0; pip < PIP_SLOTS; ++pip) {
        std::string_view state;
        if (pips && std::cmp_less(pip, needed)) {
            state = std::cmp_less(pip, team->wins) ? "won" : "left";
        }

        fields.emplace(std::format("pip_{}", pip), std::string(state));
    }

    return fields;
}

}  // namespace wh::app
