// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/presence.hh>

#include <manager/turn.hh>
#include <teams/team_records.hh>

#include <wh/sim/match.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::sim {

namespace {

// The player's slot in the engine's arrays; a player outside them, which
// only a damaged recording names, is reported instead.
std::optional<std::size_t> slot_of(MatchState& match, std::int32_t player) {
    if (static_cast<std::uint32_t>(player) >= PARTICIPANT_SLOTS) {
        match.unported.note("a recording's player outside the engine's thirteen");
        return std::nullopt;
    }

    return static_cast<std::size_t>(player);
}

// The players the engine's loops cover: the recording's, at most its
// arrays' thirteen.
std::size_t players_of(const MatchState& match) {
    return std::min<std::size_t>(match.settings.participant_count, PARTICIPANT_SLOTS);
}

// The host's teams and the others', among the teams with a worm in play
// and a player.
void count_host_teams(MatchState& match, std::int8_t host) {
    match.setup.local_player = host;
    ActiveTeams& active = match.transient.active_teams;
    active.with_player = 0;
    active.local = 0;
    active.remote = 0;

    for (std::uint32_t team = 1; team <= match.data.teams.team_count; ++team) {
        const TeamRecord& record = team_record(match, team);
        if (record.active_worm == 0 || record.player < 0) {
            continue;
        }

        ++active.with_player;

        if (record.player == host) {
            ++active.local;
        } else {
            ++active.remote;
        }
    }
}

void make_host(MatchState& match, std::size_t player, HostMark mark) {
    PlayerPresence& presence = match.transient.presence;
    presence.host_marks[player] = mark;
    presence.host = static_cast<std::int8_t>(player);
    count_host_teams(match, presence.host);
}

// The player leaves the election. The one
// candidate left, unless some players can never host, is elected; with no
// candidate, the one player who cannot host hosts, or with none of them
// the first player. The engine's own first recordings elect no one while
// candidates remain.
void leave_election(MatchState& match, std::size_t player) {
    PlayerPresence& presence = match.transient.presence;
    presence.host_marks[player] = HostMark::GONE;
    const bool early = match.settings.container_format == 1 && !match.settings.rules().first_recordings_elect();
    std::size_t candidates = 0;
    std::size_t candidate = 0;
    std::size_t unable = 0;
    std::size_t unable_player = 0;

    for (std::size_t index = 0; index < players_of(match); ++index) {
        if (presence.host_marks[index] == HostMark::CANNOT_HOST) {
            ++unable;
            unable_player = index;
        } else if (presence.host_marks[index] == HostMark::CANDIDATE) {
            ++candidates;
            candidate = index;
        }
    }

    if (candidates != 0) {
        if (candidates == 1 && unable == 0 && !early) {
            make_host(match, candidate, HostMark::ELECTED);
        }
    } else if (unable == 0) {
        make_host(match, 0, HostMark::HOSTS);
    } else if (unable == 1) {
        make_host(match, unable_player, HostMark::HOSTS);
    }
}

// The player is out of the match; the first player's leaving takes every
// other with it, the host aside.
void take_out(MatchState& match, std::size_t player) {
    PlayerPresence& presence = match.transient.presence;
    presence.in_match[player] = 0;

    if (player != 0) {
        return;
    }

    for (std::size_t index = 0; index < players_of(match); ++index) {
        presence.in_match[index] = 0;
    }

    if (presence.host >= 0) {
        presence.in_match[static_cast<std::size_t>(presence.host)] = 1;
    }
}

// A team's health, 0 when it is out.
std::int32_t team_alive_score(const MatchState& match, std::uint32_t team) {
    const TeamRecord& record = match.data.teams.teams.at(team - 1);
    if (record.eliminated != 0) {
        return 0;
    }

    std::int32_t score = 0;
    const auto worms = static_cast<std::size_t>(std::clamp(record.worm_count, 0, 8));
    for (const WormRecord& worm : std::span(record.worms).first(worms)) {
        score += worm.health;
    }

    return score;
}

// The alliances standing besides team index `quitter`'s, counted up to two
// as count them.
std::int32_t other_alliances(const MatchState& match, std::uint32_t quitter) {
    std::array<std::uint8_t, 6> seen{};
    std::int32_t standing = 0;
    for (std::uint32_t team = 0; team < match.settings.team_count && standing < 2; ++team) {
        if (team == quitter || team_alive_score(match, team + 1) <= 0) {
            continue;
        }

        std::uint8_t& alliance = seen.at(static_cast<std::size_t>(match.settings.roster[team].alliance));
        if (alliance == 0) {
            alliance = 1;
            ++standing;
        }
    }

    return standing;
}

}  // namespace

void open_quit_queue(MatchState& match) {
    const Settings& settings = match.settings;
    const PlayerPresence& presence = match.transient.presence;

    // Only when every team is the host's, out, or waiting are the other
    // players taken out.
    for (std::uint32_t team = 0; team < settings.team_count; ++team) {
        if (settings.roster[team].player != presence.host && match.data.teams.teams.at(team).eliminated == 0 &&
            presence.quit_waiting.at(team) == 0) {
            return;
        }
    }

    take_out(match, 0);
}

void reset_presence(MatchState& match) {
    const Settings& settings = match.settings;
    PlayerPresence& presence = match.transient.presence;
    presence = PlayerPresence{};
    presence.host = settings.local_participant;

    for (std::size_t player = 0; player < players_of(match); ++player) {
        presence.in_match[player] = 1;
        presence.connected[player] = 1;
        presence.host_marks[player] = settings.local_participant >= 0 ? HostMark::GONE : HostMark::CANNOT_HOST;
    }

    if (settings.local_participant >= 0) {
        if (const auto host = slot_of(match, settings.local_participant)) {
            presence.host_marks[*host] = HostMark::HOSTS;
        }

        return;
    }

    const std::size_t teams = std::min<std::size_t>(settings.team_count, settings.roster.size());
    for (std::size_t team = 0; team < teams; ++team) {
        const std::int8_t player = settings.roster[team].player;
        if (player < 0) {
            continue;
        }

        if (const auto slot = slot_of(match, player)) {
            presence.host_marks[*slot] = HostMark::CANDIDATE;
        }
    }
}

void note_leaving(MatchState& match, std::int32_t player) {
    if (player < 0) {
        return;
    }

    if (const auto slot = slot_of(match, player)) {
        match.transient.presence.leave_noted[*slot] = 1;
    }
}

void report_player(MatchState& match, std::int32_t player, PeerReportCode code) {
    const Settings& settings = match.settings;
    if (settings.participant_count == 0 || player >= settings.participant_count || player < 0 ||
        player == match.transient.presence.host) {
        return;
    }

    const auto header_format = static_cast<std::int32_t>(settings.header_format);

    if (!settings.rules().reports_by_code()) {
        player_leaves(match, player,
                      header_format >= 10  ? LeaveReason::REASON_12
                      : header_format >= 7 ? LeaveReason::REASON_11
                                           : LeaveReason::OUT_OF_STEP);
        return;
    }

    switch (code) {
    case PeerReportCode::CODE_0:
        if (const auto slot = slot_of(match, player); slot && settings.participant_versions[*slot] == 17) {
            player_leaves(match, player, LeaveReason::OUT_OF_STEP);
        }

        return;
    case PeerReportCode::CODE_MINUS_1:
        if (header_format >= 7) {
            player_leaves(match, player, LeaveReason::LEFT);
        }

        return;
    case PeerReportCode::CODE_1:
        player_leaves(match, player, LeaveReason::OUT_OF_STEP);
        return;
    case PeerReportCode::CODE_2:
        if (header_format >= 7) {
            player_leaves(match, player, LeaveReason::REASON_7);
        }

        return;
    case PeerReportCode::CODE_4:
        if (header_format >= 7) {
            player_leaves(match, player, LeaveReason::REASON_8);
        }

        return;
    default:
        // CODE_5 leaves for REASON_9, which changes nothing.
        return;
    }
}

void player_leaves(MatchState& match, std::int32_t player, LeaveReason reason) {
    if (static_cast<std::uint32_t>(player) >= PARTICIPANT_SLOTS || reason == LeaveReason::NONE ||
        reason == LeaveReason::REASON_9) {
        return;
    }

    const auto slot = static_cast<std::size_t>(player);
    PlayerPresence& presence = match.transient.presence;
    if (presence.left_reason[slot] == LeaveReason::NONE ||
        (reason != LeaveReason::LEFT && reason != LeaveReason::REASON_2)) {
        presence.left_reason[slot] = reason;
    }

    if (presence.host_marks[slot] == HostMark::CANDIDATE) {
        leave_election(match, slot);
    }

    switch (reason) {
    case LeaveReason::LEFT:
    case LeaveReason::REASON_7:
    case LeaveReason::REASON_8:
    case LeaveReason::REASON_11:
    case LeaveReason::REASON_12:
        take_out(match, slot);
        break;
    case LeaveReason::REASON_4:
    case LeaveReason::REASON_5:
        // A later recording keeps a player who dropped in, unless the host
        // is the first player or it is.
        if (!(match.settings.plays_recording && static_cast<std::int32_t>(match.settings.header_format) >= 18 &&
              slot != 0 && presence.host != 0)) {
            take_out(match, slot);
        }

        break;
    case LeaveReason::REASON_2:
    case LeaveReason::REASON_3:
        break;
    default:
        return;
    }

    presence.connected[slot] = 0;
}

bool player_quits(MatchState& match, Manager& manager, std::int32_t player) {
    const ActiveTeams& active = match.transient.active_teams;
    PlayerPresence& presence = match.transient.presence;

    // A player other than the first is not let go while a host is known and
    // no team or the last player's is in play.
    if (player != 0 && presence.host != 0 && (active.count <= 0 || active.last_player != 0)) {
        return false;
    }

    player_leaves(match, player, LeaveReason::LEFT);

    if (!match.settings.plays_recording || static_cast<std::int32_t>(match.settings.container_format) >= 17) {
        return false;
    }

    if (active.count != 0) {
        // The player whose team is in play, once gone or disconnected: its leaving (LeaveReason::LEFT) has just
        // cleared its connection, so any player of the thirteen is.
        if (active.last_player != player) {
            return false;
        }

        return slot_of(match, player).has_value();
    }

    // Between turns: unless the next turn is the host's.
    const std::int32_t team = peek_next_turn_team_keeping_spawn(manager, match);
    return team == 0 || match.settings.roster.at(static_cast<std::size_t>(team - 1)).player != presence.host;
}

std::optional<std::int32_t> pumped_quit(MatchState& match, std::int32_t first_word, std::int32_t second_word) {
    constexpr std::int32_t QUITS_FROM = 12;

    if (static_cast<std::int32_t>(match.settings.container_format) < QUITS_FROM) {
        return std::nullopt;
    }

    return quit_in_timing_report(match, first_word, second_word);
}

std::optional<std::int32_t> quit_in_timing_report(MatchState& match, std::int32_t first_word,
                                                  std::int32_t second_word) {
    constexpr std::int32_t QUIT_SIZE = 32;
    const Settings& settings = match.settings;

    if (second_word != QUIT_SIZE) {
        return std::nullopt;
    }

    // The top byte, signed, then compared unsigned.
    const std::int32_t player = first_word >> 24;
    if (static_cast<std::uint32_t>(player) >= settings.participant_count) {
        return std::nullopt;
    }

    const std::int8_t host = match.transient.presence.host;
    if (player == host) {
        return std::nullopt;
    }

    const std::int32_t peer = player == 0 ? host : 0;
    if (peer < 0) {
        match.unported.note("a first player quitting with no host");
        return std::nullopt;
    }

    if (match.setup.participant_builds_57_to_72.at(static_cast<std::size_t>(peer)) == 0) {
        return std::nullopt;
    }

    return player;
}

void peer_reached_end(MatchState& match, std::int32_t player) { note_leaving(match, player); }

void peer_reported(MatchState& match, std::int32_t player, PeerReportCode code) { report_player(match, player, code); }

void peer_left(MatchState& match, std::int32_t player, LeaveReason reason) { player_leaves(match, player, reason); }

void cancel_end_assumption(MatchState& match) {
    PlayerPresence& presence = match.transient.presence;
    presence.end_assumed = EndAssumption::NONE;
    presence.in_match = presence.in_match_before;
    presence.assumption_dropped_frame = static_cast<std::int32_t>(match.data.frame.frame);
}

bool team_quits(MatchState& match, std::int32_t team, bool flushed) {
    const Settings& settings = match.settings;
    const auto quitter = static_cast<std::uint32_t>(team - 1);
    if (quitter >= settings.team_count) {
        return false;
    }

    // From container format 17, and outside a recording, the players'
    // presence is left as it is.
    if (!settings.plays_recording || static_cast<std::int32_t>(settings.container_format) >= 17) {
        return false;
    }

    PlayerPresence& presence = match.transient.presence;
    const std::int8_t player = settings.roster[quitter].player;
    const auto slot = slot_of(match, player);
    if (!slot) {
        return false;
    }

    LeaveReason& reason = presence.left_reason[*slot];
    bool weigh_end = true;
    if (reason == LeaveReason::NONE && static_cast<std::int32_t>(settings.container_format) < 7) {
        // The oldest recordings say nothing more: the player left.
        reason = LeaveReason::REASON_11;
    } else if (presence.host != player && (reason == LeaveReason::NONE || reason == LeaveReason::OUT_OF_STEP)) {
        if (reason == LeaveReason::NONE && presence.host > 0 && player > 0) {
            // A team of another player than the first, under a host who is
            // not the first either.
            if (flushed || presence.in_match[0] == 0) {
                // Weighed at the end below.
            } else if (match.transient.active_teams.local != 0) {
                // Kept until the next command.
                presence.quit_waiting = {};
                presence.quit_queue_end = static_cast<std::int8_t>(team);
                presence.quit_waiting.at(quitter) = 1;
                return true;
            } else if (const auto alliances = other_alliances(match, quitter); alliances > 1) {
                // Two more alliances are standing: when it is the last team to
                // have played, the host may have gone and the match be ending.
                if (team == match.transient.active_teams.last_team &&
                    static_cast<std::int32_t>(match.data.frame.frame) > presence.assumption_dropped_frame) {
                    presence.end_assumed = EndAssumption::ASSUMED;
                    presence.in_match_before = presence.in_match;
                    take_out(match, 0);
                } else if (team != match.transient.active_teams.last_team &&
                           presence.end_assumed != EndAssumption::NONE) {
                    cancel_end_assumption(match);
                }
            } else {
                presence.end_assumed = EndAssumption::RULED_OUT;
                take_out(match, 0);
                weigh_end = false;
            }
        } else {
            if (reason == LeaveReason::NONE) {
                reason = LeaveReason::LEFT;
            }

            take_out(match, *slot);
        }
    }

    // An assumption that the match is ending holds only while two alliances
    // besides the team's stand.
    if (weigh_end && presence.end_assumed > EndAssumption::NONE && other_alliances(match, quitter) < 2) {
        presence.end_assumed = EndAssumption::RULED_OUT;
    }

    return false;
}

void check_end_assumption(MatchState& match, const Command& command) {
    PlayerPresence& presence = match.transient.presence;
    if (presence.end_assumed == EndAssumption::NONE) {
        return;
    }

    const ActiveTeams& active = match.transient.active_teams;

    switch (command.id) {
    case MessageId::CONTROL_SPACER:
    case MessageId::MATCH_END:
        return;
    case MessageId::FRAME:
    case MessageId::END_OF_INPUT:
        if (active.with_player == 0) {
            return;
        }

        break;
    case MessageId::CHAT:
        // A line from anyone but the host.
        if (!command.payload.empty() && command.payload.front() != presence.host) {
            cancel_end_assumption(match);
        }

        return;
    default:
        break;
    }

    if (presence.end_assumed > EndAssumption::NONE || active.remote != 0) {
        cancel_end_assumption(match);
    }
}

}  // namespace wh::sim
