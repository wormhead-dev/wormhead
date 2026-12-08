// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/next_round.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace wh::sim::setup {

namespace {

constexpr std::size_t SCHEME_STOCKPILING = 0x08;
constexpr std::size_t SCHEME_WORM_SELECT = 0x09;
constexpr std::size_t SCHEME_WINS = 0x18;
// WA.exe's alliances, as many as its team selectors.
constexpr std::size_t ALLIANCES = 6;

// The end states with no winner. It also refuses PLAYING and QUIT (and
// them again), which have gone back to the menu before.
bool decided(EndState end_state) {
    switch (end_state) {
    case EndState::DRAW:
    case EndState::FAULT:
    case EndState::UNKNOWN_7:
    case EndState::PLAYBACK_SETTLED:
    case EndState::UNKNOWN_9:
        return false;
    default:
        return true;
    }
}

// The rounds too short to count (2000 ms), and too short to name the winner
// by the standings (the local-game test, 15000 and 5000 ms); both only under the
// snapshot rule, compared signed.
bool shorter(const RoundResults& results, std::int32_t round_ms, std::int32_t turn_ms) {
    return results.snapshot_rule != 0 && (static_cast<std::int32_t>(results.match_time_ms) < round_ms ||
                                          static_cast<std::int32_t>(results.turn_time_ms) < turn_ms);
}

// A name up to its first 0, as strcmp reads it, within its field.
std::span<const std::uint8_t> c_string(std::span<const std::uint8_t> field) {
    const auto end = std::ranges::find(field, std::uint8_t{0});
    return field.first(static_cast<std::size_t>(end - field.begin()));
}

std::span<const std::uint8_t> name_field(const TeamChoice::Name& name) {
    return std::visit([](const auto& form) { return std::span<const std::uint8_t>(form); }, name);
}

// The first team selector in use with the roster
// record's name.
const TeamChoice* selector_of(const MatchRequest& request, const RosterRecord& record) {
    const auto wanted = c_string(record.name);

    for (const auto& team : request.teams) {
        if (team && std::ranges::equal(c_string(name_field(team->name)), wanted)) {
            return &*team;
        }
    }

    return nullptr;
}

// The played round's roster record of the team's name: the team store's
// record finds by name holds what the round left it.
const RosterRecord* record_of(std::span<const RosterRecord> roster, const TeamChoice& team) {
    const auto wanted = c_string(name_field(team.name));
    const auto found = std::ranges::find_if(
        roster, [&wanted](const RosterRecord& record) { return std::ranges::equal(c_string(record.name), wanted); });
    return found == roster.end() ? nullptr : &*found;
}

// A team in use of the next round, in selector order, with its alliance as
// the match's teams and scheme setup numbers it: by first appearance. One past
// WA.exe's six alliances has none, -1; its setup stops on it.
struct NumberedTeam {
    const TeamChoice* team = nullptr;
    std::int8_t alliance = -1;
};

std::vector<NumberedTeam> numbered_teams(const MatchRequest& request) {
    std::array<std::int8_t, ALLIANCES> number{};
    std::ranges::fill(number, std::int8_t{-1});
    std::int8_t seen = 0;
    std::vector<NumberedTeam> teams;

    for (const auto& team : request.teams) {
        if (!team) {
            continue;
        }

        NumberedTeam& numbered = teams.emplace_back(NumberedTeam{.team = &*team, .alliance = -1});
        if (team->alliance < 0 || std::cmp_greater_equal(team->alliance, ALLIANCES)) {
            continue;
        }

        std::int8_t& alliance = number[static_cast<std::size_t>(team->alliance)];
        if (alliance < 0) {
            alliance = seen++;
        }

        numbered.alliance = alliance;
    }

    return teams;
}

// The match's teams and scheme setup at the next launch: the lobby's player rows, local
// row and team selectors in use, as they are. A selector holds its team's wins
// (byte 0x02), which counts after every round.
MatchRequest next_roster(const MatchRequest& counted, const MatchRequest& roster) {
    MatchRequest next = counted;
    next.players = roster.players;
    next.local_slot = roster.local_slot;
    next.local_name = roster.local_name;
    next.teams = roster.teams;
    return next;
}

// Whether the round ends the match.
std::expected<bool, SetupStop> count_winner(MatchRequest& request, const PreMatch& launched,
                                            const RoundResults& results) {
    const auto wins_needed = static_cast<std::int8_t>(launched.scheme[SCHEME_WINS]);

    if (results.top_team <= 0 || !decided(results.end_state) || shorter(results, 2000, 2000)) {
        return false;
    }

    const auto top = round_winner(results);
    const std::int32_t local = top ? static_cast<std::int32_t>(*top) : -1;
    if (local >= 6) {
        return false;
    }

    if (local < 0) {
        if (results.snapshot_layout != 0) {
            return std::unexpected(SetupStop{SetupBlocker::UNPORTED, "a short round's winner from the layout's table"});
        }

        return wins_needed <= 0;
    }

    const SettingsBlock& settings = launched.settings;
    const RosterRecord& winner = settings.roster[static_cast<std::size_t>(local)];
    // Every team of the winner's alliance, the winner among them, has one
    // more win; then the team selectors'.
    const auto wins = static_cast<std::uint8_t>(winner.wins + 1);

    if (const TeamChoice* const selector = selector_of(request, winner)) {
        const std::int8_t alliance = selector->alliance;

        for (auto& team : request.teams) {
            if (team && team->alliance == alliance) {
                team->wins = static_cast<std::uint8_t>(team->wins + 1);
            }
        }
    }

    return std::int32_t{wins} >= std::int32_t{wins_needed};
}

}  // namespace

std::expected<CountedRound, SetupStop> count_round(const MatchRequest& played, const PreMatch& launched,
                                                   const RoundResults& results) {
    CountedRound counted{.outcome = RoundOutcome::QUIT, .request = played};

    // An end state above 1, compared unsigned.
    if (results.end_state == EndState::PLAYING || results.end_state == EndState::QUIT) {
        return counted;
    }

    // Settings 0x44A, set when the scheme asks for no wins.
    if (launched.settings.launch_flags[1] != 0) {
        counted.outcome = RoundOutcome::MATCH_OVER;
        return counted;
    }

    const auto over = count_winner(counted.request, launched, results);
    if (!over) {
        return std::unexpected(over.error());
    }

    counted.outcome = *over ? RoundOutcome::MATCH_OVER : RoundOutcome::NEXT_ROUND;
    return counted;
}

// End states PLAYING and QUIT twice over.
std::optional<std::size_t> round_winner(const RoundResults& results) {
    if (results.top_team <= 0 || results.end_state == EndState::PLAYING || results.end_state == EndState::QUIT ||
        !decided(results.end_state) || shorter(results, 15000, 5000)) {
        return std::nullopt;
    }

    return static_cast<std::size_t>(results.top_team - 1);
}

MatchRequest next_round_request(const MatchRequest& counted, const PreMatch& launched, const RoundResults& results) {
    return next_round_request(counted, launched, results, counted);
}

MatchRequest next_round_request(const MatchRequest& counted, const PreMatch& launched, const RoundResults& results,
                                const MatchRequest& roster) {
    MatchRequest next = next_roster(counted, roster);
    const SettingsBlock& settings = launched.settings;
    const std::span<const RosterRecord> played = std::span(settings.roster).first(settings.team_count);
    const std::vector<NumberedTeam> teams = numbered_teams(next);
    AllianceChoice& alliances = next.alliances;
    alliances.mode = static_cast<std::uint16_t>(launched.earlier_games);

    // The lead alliance and each alliance's opening team move on, and wrap
    // against the alliances and teams of the next round.
    std::size_t count = 0;
    for (const NumberedTeam& numbered : teams) {
        count = std::max(count, static_cast<std::size_t>(numbered.alliance + 1));
    }

    const std::int32_t lead = settings.first_alliance + 1;
    alliances.lead = static_cast<std::int8_t>(std::cmp_greater_equal(lead, count) ? 0 : lead);
    alliances.entries.assign(count, {});

    for (std::size_t alliance = 0; alliance < count; ++alliance) {
        const auto in = std::ranges::count(teams, static_cast<std::int8_t>(alliance), &NumberedTeam::alliance);
        const std::int32_t opening = settings.alliances[alliance].opening_team + 1;
        alliances.entries[alliance].first_team = static_cast<std::int8_t>(opening >= in ? 0 : opening);
    }

    // With stockpiling, from the second round on, each alliance's weapons
    // from the first of its teams that played the round and is not
    // passive: what the round's results left that team's alliance, which
    // the teams' refresh after the match stores by the team's name.
    if (launched.scheme[SCHEME_STOCKPILING] != 0 && static_cast<std::int32_t>(launched.earlier_games) > 0) {
        for (const NumberedTeam& numbered : teams) {
            const RosterRecord* const record = record_of(played, *numbered.team);
            if (numbered.alliance < 0 || record == nullptr || record->passive != 0) {
                continue;
            }

            AllianceChoice::Entry& entry = alliances.entries[static_cast<std::size_t>(numbered.alliance)];
            if (entry.stocked_weapons) {
                continue;
            }

            std::array<std::uint8_t, STOCKED_WEAPONS_SIZE> row{};
            const auto alliance = static_cast<std::size_t>(record->alliance);

            if (alliance < results.alliance_ammo.size()) {
                for (std::size_t kind = 0; kind < WEAPON_KINDS; ++kind) {
                    const auto ammo = static_cast<std::uint16_t>(results.alliance_ammo[alliance][kind]);
                    row[2 * kind] = static_cast<std::uint8_t>(ammo);
                    row[(2 * kind) + 1] = static_cast<std::uint8_t>(ammo >> 8);
                }
            }

            entry.stocked_weapons = row;
        }
    }

    // The recording's writer writes the worm select for logic -1 to 1 when the scheme
    // has it.
    alliances.worm_select.reset();

    if (next.logic_version >= -1 && next.logic_version <= 1 && launched.scheme[SCHEME_WORM_SELECT] != 0) {
        alliances.worm_select = settings.worm_select;
    }

    // The recording's writer writes the active scheme as the played round's
    // expansion left it: with team weapons, their stores.
    next.scheme = launched.scheme;
    next.rolling_seed = launched.rolling_seed;
    return next;
}

}  // namespace wh::sim::setup
