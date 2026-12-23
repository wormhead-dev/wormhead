// SPDX-License-Identifier: GPL-3.0-or-later
// A turn's end and the round's: the teardown, the instant replay's request,
// the alliances that lose, the round's end test and the speech that follows
// a turn.
#include <manager/lines.hh>
#include <manager/manager_sound.hh>
#include <manager/standings.hh>
#include <manager/turn.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/send.hh>
#include <match/simultaneous_turns.hh>
#include <teams/team_records.hh>

#include <wh/sim/messages/signal.hh>
#include <wh/sim/messages/team_header.hh>
#include <wh/sim/messages/team_message.hh>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <span>

namespace wh::sim {

namespace {

std::span<const WormRecord> worms_of(const TeamRecord& record) {
    return std::span(record.worms)
        .first(
            static_cast<std::size_t>(std::clamp(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size()))));
}

std::int32_t team_health(const TeamRecord& record) {
    std::uint32_t total = 0;

    for (const WormRecord& worm : worms_of(record)) {
        total += static_cast<std::uint32_t>(worm.health);
    }

    return static_cast<std::int32_t>(total);
}

// A team's health, 0 once it is out.
std::int32_t standing_health(const MatchState& match, std::uint32_t team) {
    const TeamRecord& record = match.data.teams.teams[team - 1];
    return record.eliminated != 0 ? 0 : team_health(record);
}

std::uint32_t team_count(const MatchState& match) { return std::min<std::uint32_t>(match.data.teams.team_count, 6); }

// The alliances with a team still in play that `accept` takes.
using Accept = bool (*)(const RosterTeam& roster);

std::int32_t count_alliances(const MatchState& match, Accept accept) {
    std::array<bool, 256> seen{};

    for (std::uint32_t team = 0; team < team_count(match); ++team) {
        const TeamRecord& record = match.data.teams.teams[team];
        if (record.eliminated != 0 || team_health(record) <= 0) {
            continue;
        }

        const RosterTeam& roster = match.settings.roster[team];
        if (accept(roster)) {
            seen[static_cast<std::uint8_t>(roster.alliance)] = true;
        }
    }

    return static_cast<std::int32_t>(std::ranges::count(std::span(seen).first(6), true));
}

// A team still in play whose health outlasts its pending damage
// surrenders (message SURRENDER).
std::int32_t surrender(Manager& manager, MatchDelivery& delivery, std::uint32_t team) {
    static_cast<void>(manager);
    MatchState& match = delivery.context();
    const TeamRecord& record = team_record(match, team);
    // Both callers pass a team still in play; WA.exe checks again.
    assert(record.eliminated == 0);
    std::uint32_t health = 0;
    std::uint32_t pending = 0;

    for (const WormRecord& worm : worms_of(record)) {
        health += static_cast<std::uint32_t>(worm.health);
        pending += worm.pending_damage;
    }

    if (static_cast<std::int32_t>(health - pending) <= 0) {
        return 0;
    }

    send_manager(delivery, Surrender{.team = static_cast<std::int32_t>(team)});
    return 1;
}

}  // namespace

void end_turn(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    if (simultaneous_turn(match)) {
        end_simultaneous_turns(manager, delivery);
        return;
    }

    // The game log's line is statistics.
    // WA.exe sends the three from one buffer; no handler writes into it, so
    // each is sent with its own words, the same.
    const auto team = static_cast<std::int32_t>(turn.team);
    send_manager(delivery, TurnEnds{.team = team});
    send_manager(delivery, WormTurnOver{.team = team});
    send_manager(delivery, RetreatEnds{.team = team});
    turn.retreat_expired = 0;
    turn.retreat_active = 0;
    turn.retreat_time_ms = 0;
    turn.team = 0;
    turn.worm = 0;
    turn.worm_turn_ended = 0;
    turn.crate_shower_left = 0;
    turn.timer_target = 0;
    reset_focus(delivery, ALL_FOCUS_REASONS);
    if (match.settings.round_ends_with_turn) {
        match.data.random.game_state = GameState::OVER;
    }

    match.data.frame.turn_team = 0;
}

bool round_over(const Manager& manager, const MatchState& match) {
    if (match.data.random.game_state != GameState::PLAYING) {
        return true;
    }

    const Settings& settings = match.settings;
    if (settings.no_team_draw_after_delay && manager.turn.round_time_left_ms == 0 && manager.turn.team == 0) {
        return true;
    }

    // A team with a player (it leaves out passive teams under win condition
    // 1, which never asks it), or one without.
    const auto with_player = [](const RosterTeam& roster) { return roster.player >= 0; };
    const auto without_player = [](const RosterTeam& roster) { return roster.passive == 0 && roster.player < 0; };

    switch (settings.win_condition) {
    case WinCondition::LAST_ALLIANCE:
        if (settings.rules().lone_alliance_plays_on() && settings.alliance_count == 1) {
            return standing_alliances(match) < 1;
        }

        return standing_alliances(match) < 2;
    case WinCondition::PLAYERS_VS_COMPUTER:
        return count_alliances(match, with_player) < 1 || count_alliances(match, without_player) < 1;
    case WinCondition::PLAYERS_SURVIVE:
        return count_alliances(match, with_player) < 1;
    default:
        return true;
    }
}

std::int32_t standing_alliances(const MatchState& match) {
    return count_alliances(match, [](const RosterTeam&) { return true; });
}

void request_replay(Manager& manager, MatchState& match) {
    TurnSync& sync = match.transient.sync;

    // A match over a network has no instant replay.
    if (match.setup.network || sync.replaying != 0 || sync.snapshot_taken == 0 || manager.turn.last_team == 0) {
        return;
    }

    const std::uint32_t kills = match.data.teams.turn_kills;
    const auto damage = static_cast<std::uint32_t>(match.data.teams.teams[0].previous_alliance_group);
    bool cooldown = true;
    if (kills < match.settings.replay_kills && damage < match.settings.replay_damage) {
        if (static_cast<std::int32_t>(damage) <= 0) {
            return;
        }

        if (match.transient.replay_wanted != 0) {
            cooldown = false;
        } else {
            if (!round_over(manager, match)) {
                return;
            }

            if (match.settings.replay_kills >= 0x14) {
                return;
            }
        }
    }

    if (cooldown && match.transient.replay_wanted == 0 && match.data.frame.frame - sync.snapshot_frame > 1000) {
        return;
    }

    sync.snapshot_taken = 0;
    sync.replay_requested = 1;
    match.transient.replay_wanted = 0;
}

std::int32_t surrender_lost_alliances(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    std::int32_t total = 0;
    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        if (match.data.teams.teams[team - 1].eliminated != 0) {
            continue;
        }

        // A worm that had to survive has died in the alliance.
        const std::int32_t alliance = match.settings.roster[team - 1].alliance;
        bool lost = false;
        for (std::uint32_t other = 0; other < team_count(match) && !lost; ++other) {
            if (static_cast<std::uint8_t>(match.settings.roster[other].alliance) !=
                static_cast<std::uint8_t>(alliance)) {
                continue;
            }

            const TeamRecord& record = match.data.teams.teams[other];
            const auto worms = worms_of(record);
            for (std::size_t worm = 0; worm < worms.size(); ++worm) {
                if (worms[worm].health <= 0 && match.settings.roster[other].must_survive[worm] != 0) {
                    lost = true;
                }
            }
        }

        if (lost) {
            total += surrender(manager, delivery, team);
        }
    }

    return total;
}

std::int32_t surrender_unprotected_alliances(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    std::int32_t total = 0;
    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        if (match.data.teams.teams[team - 1].eliminated != 0) {
            continue;
        }

        const auto alliance = static_cast<std::uint8_t>(settings.roster[team - 1].alliance);
        // A passive team of the alliance is out.
        bool lost = false;
        for (std::uint32_t other = 0; other < team_count(match) && !lost; ++other) {
            const RosterTeam& roster = settings.roster[other];
            if (static_cast<std::uint8_t>(roster.alliance) != alliance || roster.passive == 0) {
                continue;
            }

            const TeamRecord& record = match.data.teams.teams[other];
            if (record.eliminated != 0 || record.worm_count <= 0 || team_health(record) <= 0) {
                lost = true;
            }
        }

        // A passive team none of whose active allies stands.
        if (!lost && settings.win_condition == WinCondition::LAST_ALLIANCE && settings.roster[team - 1].passive != 0) {
            std::int32_t standing = 0;

            for (std::uint32_t other = 0; other < team_count(match); ++other) {
                const RosterTeam& roster = settings.roster[other];
                if (static_cast<std::uint8_t>(roster.alliance) != alliance || roster.passive != 0) {
                    continue;
                }

                const TeamRecord& record = match.data.teams.teams[other];
                if (record.eliminated != 0 || record.worm_count <= 0) {
                    continue;
                }

                if (team_health(record) > 0) {
                    ++standing;
                }
            }

            lost = standing == 0;
        }

        if (lost) {
            total += surrender(manager, delivery, team);
        }
    }

    return total;
}

void show_damage(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    send_manager(delivery, ShowDamage{});

    for (std::int32_t team = 1; team <= manager.frame.team_count && team <= 6; ++team) {
        TeamRecord& record = team_record(match, static_cast<std::uint32_t>(team));
        const auto count = std::clamp(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size()));
        for (std::int32_t worm = 0; worm < count; ++worm) {
            WormRecord& worm_record = record.worms[static_cast<std::size_t>(worm)];
            if (worm_record.pending_damage != 0 && worm_record.control_state == WormState::DEAD) {
                worm_record.pending_damage = 0;
            }
        }
    }
}

void blow_up_dead_worm(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    std::int32_t best_team = 0;
    std::int32_t best_worm = 0;
    std::int32_t best_x = 0;
    bool found = false;

    for (std::int32_t team = 1; team <= manager.frame.team_count && team <= 6; ++team) {
        const TeamRecord& record = team_record(match, static_cast<std::uint32_t>(team));
        const auto count = std::clamp(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size()));
        for (std::int32_t worm = 1; worm <= count; ++worm) {
            const WormRecord& worm_record = record.worms[static_cast<std::size_t>(worm - 1)];
            if (worm_record.health != 0 || worm_record.control_state == WormState::DEAD) {
                continue;
            }

            const ObjectId object = find_worm(delivery.objects(), team, worm);
            if (object == NO_OBJECT) {
                continue;
            }

            std::int32_t x = 0;
            delivery.call(object, [&](auto& kind, MatchDelivery&) {
                if constexpr (std::is_same_v<std::remove_cvref_t<decltype(kind)>, Worm>) {
                    x = kind.entity.block.x.raw();
                }
            });

            if (!found || x < best_x) {
                best_team = team;
                best_worm = worm;
                best_x = x;
                found = true;
            }
        }
    }

    if (!found) {
        return;
    }

    const ObjectId winner = find_worm(delivery.objects(), best_team, best_worm);
    assert(winner != NO_OBJECT);
    send_to(delivery, winner, Collapse{}, PAYLOAD_SIZE);  // WA.exe's 1032 bytes
}

bool say_queued_reaction(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const auto say = [&](std::uint32_t team, std::uint32_t worm) {
        WormRecord& record = worm_record(match, team, worm);
        const auto reaction = static_cast<std::int32_t>(record.queued_reactions);
        record.queued_reactions = 0;

        if (reaction == 0) {
            return false;
        }

        const std::int32_t table = reaction >= 0x0E ? 0x0D : reaction - 1;
        say_reaction(delivery, ~(table + 5), team_line_kind(match.settings.roster[team - 1].speech_bank), record.name,
                     QUEUED_REACTION_LISTS + table, reaction);
        return true;
    };

    if (!simultaneous_active(match)) {
        const std::uint32_t team = manager.turn.last_team;
        if (team == 0) {
            return false;
        }

        return say(team, manager.turn.last_worm);
    }

    // Every team that killed in the window queued a reaction on its own
    // shooter; the holder's shown worm is said first, then the rest in order.
    const std::uint32_t last_team = manager.turn.last_team;
    const std::uint32_t last_worm = manager.turn.last_worm;
    if (last_team >= 1 && last_team <= SIMULTANEOUS_TEAM_SLOTS && last_worm >= 1 && last_worm <= 8 &&
        say(last_team, last_worm)) {
        return true;
    }

    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, SIMULTANEOUS_TEAM_SLOTS);
    for (std::uint32_t team = 1; team <= teams; ++team) {
        for (std::uint32_t worm = 1; worm <= 8; ++worm) {
            if (say(team, worm)) {
                return true;
            }
        }
    }

    return false;
}

std::int32_t surrender_absent_teams(Manager&, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;

    // A recording of two players or more, or a match over a
    // network.
    if (settings.plays_recording ? settings.participant_count <= 1 : !match.setup.network) {
        return 0;
    }

    const PlayerPresence& presence = match.transient.presence;
    // Over a network the session says who is still there, else the
    // engine's flags.
    const auto absent = [&](std::size_t slot) {
        if (match.setup.network) {
            return !match.local_input.peers.present[slot];
        }

        return presence.in_match[slot] == 0;
    };
    std::int32_t surrendered = 0;
    const std::size_t teams = std::min<std::size_t>(settings.team_count, settings.roster.size());
    for (std::size_t index = 0; index < teams; ++index) {
        const TeamRecord& record = match.data.teams.teams[index];
        const std::int8_t player = settings.roster[index].player;
        if (record.eliminated != 0 || player < 0) {
            continue;
        }

        const auto slot = static_cast<std::size_t>(player);
        if (slot >= PARTICIPANT_SLOTS || !absent(slot) || presence.leave_noted[slot] != 0) {
            continue;
        }

        send_registered(delivery, 0, RegistryKind::MANAGER, Surrender{.team = static_cast<std::int32_t>(index + 1)}, 4);
        // A team named with '!' clears the queue, unless the names are plain
        // or the reaction texts are sets 6, or 3 by the rules.
        const std::uint8_t set = match.setup.message_set;
        const bool clear = match.setup.plain_team_names == 0 && record.name[0] == '!' && set != 6 &&
                           (set != 3 || settings.rules().reaction_set_3_clears_queue());
        say(delivery, team_line_kind(settings.roster[index].speech_bank), clear ? 1 : 0,
            LineText{.kind = LineTextKind::STRING, .id = SURRENDER_STRING, .name = line_name(record.name)});
        ++surrendered;
    }

    return surrendered;
}

bool react_to_turn(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    finish_simultaneous_shot_stats(match);
    const auto done = [&] {
        turn.kills = 0;
        turn.damage_dealt = 0;
        turn.fired = 0;
        turn.status_teams.fill(0);
        turn.killed_by_team = 0;
        turn.ally_kill_team = 0;
        turn.self_kill_team = 0;
        turn.worm_died = 0;
        turn.highest_damage = 0;
        turn.highest_damage_team = 0;
    };

    // The shooter's statistics.
    if (turn.last_team != 0 && turn.fired != 0) {
        WormRecord& worm = worm_record(match, turn.last_team, turn.last_worm);
        ++worm.shots_fired;

        if (turn.damage_dealt == 0) {
            ++worm.shots_missed;
        }

        if (turn.kills > static_cast<std::uint32_t>(worm.most_kills_in_a_turn)) {
            worm.most_kills_in_a_turn = static_cast<std::int32_t>(turn.kills);
        }

        if (turn.damage_dealt > static_cast<std::uint32_t>(worm.most_damage_in_a_turn)) {
            worm.most_damage_in_a_turn = static_cast<std::int32_t>(turn.damage_dealt);
        }
    }

    // The turn's line, one at most, in a team's voice.
    using ids::SpeechCategory;
    const auto line = [&](std::uint32_t team, SpeechCategory said) {
        queue_team_line(delivery, team, said);
        done();
        return true;
    };
    const auto nearest_to = [&](std::uint32_t team) {
        return nearest_other_team_or(match, team, turn.active_worm_x, turn.active_worm_y);
    };

    if (turn.self_kill_team != 0) {
        // A team that hurt itself: "stupid" or "oi, nutter" from the nearest
        // other team, or its own "bummer", by the draw's high half.
        const std::uint32_t team = turn.self_kill_team;
        const bool valid_team = static_cast<std::uint32_t>(team - 1) < SIMULTANEOUS_TEAM_SLOTS;
        const bool simultaneous =
            simultaneous_active(match) && match.simultaneous_turns.has_value() && turn.cursors.placing_worms == 0;
        const bool shot_ended =
            simultaneous ? valid_team && match.simultaneous_turns.value().teams[team - 1].shot_ended_turn != 0
                         : turn.shot_ended_turn != 0;
        if (valid_team) {
            const TeamRecord& record = team_record(match, team);
            if (record.eliminated == 0 && team_health(record) != 0 && shot_ended) {
                const std::uint32_t nearest = nearest_to(team);

                switch ((draw_match_random(match) >> 16) % 3) {
                case 0:
                    queue_team_line(delivery, nearest, SpeechCategory::STUPID);
                    break;
                case 1:
                    queue_team_line(delivery, nearest, SpeechCategory::OI_NUTTER);
                    break;
                default:
                    queue_team_line(delivery, team, SpeechCategory::BUMMER);
                    break;
                }
            }
        }

        done();
        return true;
    }

    if (turn.reacted == 0 && turn.damage_dealt != 0 && turn.speech_team != 0) {
        turn.reacted = 1;
        return line(turn.speech_team, SpeechCategory::FIRST_BLOOD);
    }

    if (turn.ally_kill_team != 0 && standing_health(match, turn.ally_kill_team) != 0) {
        return line(turn.ally_kill_team, SpeechCategory::TRAITOR);
    }

    // Per status band, from the best: perfect, amazing, excellent, brilliant.
    constexpr std::array STATUS_LINES{SpeechCategory::PERFECT, SpeechCategory::AMAZING, SpeechCategory::EXCELLENT,
                                      SpeechCategory::BRILLIANT};

    for (std::size_t band = 0; band < STATUS_LINES.size(); ++band) {
        if (turn.status_teams[band] != 0) {
            return line(turn.status_teams[band], STATUS_LINES[band]);
        }
    }

    if (turn.killed_by_team != 0 && standing_health(match, turn.killed_by_team) != 0) {
        return line(turn.killed_by_team, SpeechCategory::REVENGE);
    }

    if (turn.worm_died != 0 && turn.last_team != 0) {
        return line(turn.last_team, SpeechCategory::FATALITY);
    }

    if (turn.damage_dealt != 0 && turn.highest_damage_team != 0 &&
        standing_health(match, turn.highest_damage_team) != 0) {
        // The team hurt most swears revenge, by the draw's high half.
        constexpr std::array THREATS{SpeechCategory::ILL_GET_YOU, SpeechCategory::JUST_YOU_WAIT,
                                     SpeechCategory::YOULL_REGRET_THAT};
        return line(turn.highest_damage_team, THREATS[(draw_match_random(match) >> 16) % THREATS.size()]);
    }

    if (turn.damage_dealt == 0 && turn.fired != 0 && turn.speech_team != 0) {
        // A shot that hurt nobody: the nearest other team says "missed", or
        // the shooter "oops", by bit 16 of the draw.
        const std::uint32_t nearest = nearest_to(turn.speech_team);

        if ((draw_match_random(match) & 0x10000U) != 0) {
            return line(nearest, SpeechCategory::MISSED);
        }

        return line(turn.speech_team, SpeechCategory::OOPS);
    }

    done();
    return false;
}

bool announce_standing_team(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    std::uint32_t& cursor = manager.turn.standing_cursor;
    // The update calls it only once the cursor is set to 1, and it only
    // rises, so team 0's record (WA.exe would read before the records) is
    // never read.
    assert(cursor != 0);

    while (cursor <= team_count(match)) {
        const std::uint32_t team = cursor;
        const TeamRecord& record = team_record(match, team);
        bool standing = record.eliminated == 0 && team_health(record) > 0;
        if (standing && match.settings.no_team_draw_after_delay) {
            // The round ended on time: only the alliance on top of the standings
            // stands.
            const std::int32_t first = standings_leader(match);
            const std::int32_t alliance =
                first == 0 ? -1 : match.settings.roster[static_cast<std::size_t>(first - 1)].alliance;
            standing = static_cast<std::int8_t>(alliance) ==
                       static_cast<std::int32_t>(static_cast<std::uint8_t>(match.settings.roster[team - 1].alliance));
        }

        if (!standing) {
            ++cursor;
            continue;
        }

        // A flawless win when none of its worms was hurt, else a
        // victory.
        std::uint32_t received = 0;

        for (const WormRecord& worm : std::span(record.worms)
                                          .first(static_cast<std::size_t>(std::clamp(
                                              record.worm_count, 0, static_cast<std::int32_t>(record.worms.size()))))) {
            received += worm.damage_received;
        }

        queue_team_line(delivery, team, received != 0 ? ids::SpeechCategory::VICTORY : ids::SpeechCategory::FLAWLESS);
        const RosterTeam& roster = match.settings.roster[team - 1];
        if (roster.passive == 0) {
            say_reaction(delivery, -2, team_line_kind(roster.speech_bank), record.name, VICTORY_LIST);
        }

        send_registered(delivery, static_cast<std::int32_t>(team), RegistryKind::TEAM, Celebrate{});
        hold_physics(match, 150);
        ++cursor;
        return true;
    }

    return false;
}

}  // namespace wh::sim
