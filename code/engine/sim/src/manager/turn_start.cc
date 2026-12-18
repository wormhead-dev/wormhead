// SPDX-License-Identifier: GPL-3.0-or-later
// Who plays next and a turn's start: the round-robin scheduler and
// the turn's start with the turn's new wind.
#include <manager/lines.hh>
#include <manager/turn.hh>
#include <match/draws.hh>
#include <match/realtime.hh>
#include <match/send.hh>
#include <teams/team_records.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/messages/set_wind_target.hh>
#include <wh/sim/messages/team_header.hh>
#include <wh/sim/messages/team_message.hh>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <span>

namespace wh::sim {

namespace {

using math::wrapping_sub;

constexpr std::int32_t WIND_LINE_LIST = 1714;  // spoken while the round's last three minutes run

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

// The manager takes the team's active worm; one already placed gives its
// place.
void take_active_worm(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const TeamRecord& record = team_record(match, turn.team);
    turn.worm = record.active_worm;

    if (worm_record(match, turn.team, turn.worm).control_state == WormState::AWAITING_SPAWN) {
        return;
    }

    const ObjectId worm =
        find_worm(delivery.objects(), static_cast<std::int32_t>(turn.team), static_cast<std::int32_t>(turn.worm));
    if (worm == NO_OBJECT) {
        return;
    }

    delivery.call(worm, [&](auto& object, MatchDelivery&) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            turn.active_worm_x = object.entity.block.x;
            turn.active_worm_y = object.entity.block.y;
        }
    });
}

// The turn's wind. A fixed wind is the scheme's strength; else up to ten
// draws look for one that differs from the last by a twentieth at least,
// leaning away from the side the turn's worm stands on.
void change_wind(MatchDelivery& delivery, std::int32_t worm_x) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    std::int32_t wind = 0;
    if (settings.fixed_wind) {
        wind = math::Fixed::from_int(settings.max_wind).raw() / 350;
    } else {
        const std::int32_t width = match.setup.map_width;
        if (width == 0) {
            match.unported.note("a division WA.exe faults on (the wind on a map without width)");
            return;
        }

        const std::int32_t lean = settings.wind_bias * (width / 2 - (worm_x >> 16)) / width;
        std::int32_t strength = 0;

        for (std::int32_t tries = 10;;) {
            const auto draw = static_cast<std::uint8_t>(draw_match_random(match));
            const std::int32_t step = std::clamp(draw % 21 + lean - 10, -10, 10);
            strength = math::Fixed::from_int(step).raw() / 35;

            if (--tries == 0) {
                break;
            }

            if (math::wrapping_abs(wrapping_sub(strength, match.world.water.wind)) >= 3276) {
                break;
            }
        }

        wind = strength * settings.max_wind / 100;
    }

    send_manager(delivery, SetWindTarget{.wind = math::Fixed::from_raw(wind)});
}

}  // namespace

void hold_physics(MatchState& match, std::int32_t frames) {
    if (match.data.frame.physics_countdown >= -frames) {
        match.data.frame.physics_countdown = frames;
    }

    if (match.transient.lose_control_timer >= -frames) {
        match.transient.lose_control_timer = frames;
    }
}

bool worm_out_of_control(const MatchState& match, std::uint32_t team, std::uint32_t worm) {
    switch (match.data.teams.teams[team - 1].worms[worm - 1].control_state) {
    case WormState::FLYING:
    case WormState::TUMBLING:
    case WormState::FALLEN:
    case WormState::OFF_SIDE:
    case WormState::DROWNING:
    case WormState::TUMBLING_NEW:
        return true;
    default:
        return false;
    }
}

bool worm_awaits_placement(const MatchState& match) {
    const TeamRegion& teams = match.data.teams;
    for (std::uint32_t team = 0; team < teams.team_count && team < teams.teams.size(); ++team) {
        const TeamRecord& record = teams.teams[team];
        if (record.eliminated != 0) {
            continue;
        }

        if (std::ranges::any_of(worms_of(record), [](const WormRecord& worm) {
                return worm.control_state == WormState::AWAITING_SPAWN;
            })) {
            return true;
        }
    }

    return false;
}

bool dead_worm_standing(const Manager& manager, const MatchState& match) {
    for (std::int32_t team = 0; team < manager.frame.team_count && team < 6; ++team) {
        if (std::ranges::any_of(
                worms_of(match.data.teams.teams[static_cast<std::size_t>(team)]),
                [](const WormRecord& worm) { return worm.health == 0 && worm.control_state != WormState::DEAD; })) {
            return true;
        }
    }

    return false;
}

bool damage_to_show(const Manager& manager, const MatchState& match) {
    for (std::int32_t team = 0; team < manager.frame.team_count && team < 6; ++team) {
        if (std::ranges::any_of(worms_of(match.data.teams.teams[static_cast<std::size_t>(team)]),
                                [](const WormRecord& worm) { return worm.pending_damage != 0; })) {
            return true;
        }
    }

    return false;
}

void seed_turn_cursors(Manager& manager, const MatchState& match) {
    const Settings& settings = match.settings;
    TurnCursors& cursors = manager.turn.cursors;
    cursors.alliance = static_cast<std::uint32_t>(static_cast<std::int32_t>(settings.first_alliance));
    const std::size_t alliances = std::min<std::size_t>(settings.alliance_count, cursors.teams.size());
    for (std::size_t alliance = 0; alliance < alliances; ++alliance) {
        const std::int32_t opening = settings.alliance_opening_team[alliance];

        if (!settings.rules().cursors_by_roster()) {
            cursors.teams[alliance] = static_cast<std::uint32_t>(opening + 1);
            continue;
        }

        // The opening-th of the alliance's teams, counted in roster order.
        std::int32_t remaining = opening;
        std::int32_t team = 0;
        for (; team < settings.team_count; ++team) {
            if (static_cast<std::size_t>(team) >= settings.roster.size()) {
                break;
            }

            if (settings.roster[static_cast<std::size_t>(team)].alliance != static_cast<std::int32_t>(alliance)) {
                continue;
            }

            if (remaining == 0) {
                break;
            }

            --remaining;
        }

        cursors.teams[alliance] = static_cast<std::uint32_t>(team + 1);
    }
}

std::int32_t next_turn_team(Manager& manager, MatchState& match) {
    const bool placing = worm_awaits_placement(match);
    TurnCursors& cursors = manager.turn.cursors;
    if (!placing && cursors.placing_worms != 0) {
        seed_turn_cursors(manager, match);
        cursors.placing_worms = 0;
        match.data.teams.worm_awaiting_spawn = 0;
    }

    const auto alliances = static_cast<std::int32_t>(match.settings.alliance_count);
    const auto teams = static_cast<std::int32_t>(manager.turn.scheduler_team_count);
    if (alliances == 0 || teams == 0) {
        match.unported.note("a division WA.exe faults on (a turn order without alliances or teams)");
        return 0;
    }

    for (std::int32_t alliance_pass = 0; alliance_pass < 6; ++alliance_pass) {
        const auto alliance = static_cast<std::int32_t>(cursors.alliance);
        cursors.alliance = static_cast<std::uint32_t>((alliance + 1) % alliances);

        if (alliance < 0 || alliance >= 6) {
            match.unported.note("an alliance cursor past the six alliances");
            return 0;
        }

        std::uint32_t& cursor = cursors.teams[static_cast<std::size_t>(alliance)];

        for (std::int32_t team_pass = 0; team_pass < 6; ++team_pass) {
            const auto team = static_cast<std::int32_t>(cursor);
            cursor = static_cast<std::uint32_t>(team % teams + 1);

            if (team < 1 || team > 6) {
                match.unported.note("a team cursor past the six teams");
                continue;
            }

            const RosterTeam& roster = match.settings.roster[static_cast<std::size_t>(team - 1)];
            if (static_cast<std::uint8_t>(roster.alliance) != alliance) {
                continue;
            }

            const TeamRecord& record = match.data.teams.teams[static_cast<std::size_t>(team - 1)];
            if (record.eliminated != 0 || record.worm_count <= 0 || team_health(record) <= 0) {
                continue;
            }

            if (placing) {
                if (std::ranges::any_of(worms_of(record), [](const WormRecord& worm) {
                        return worm.control_state == WormState::AWAITING_SPAWN;
                    })) {
                    return team;
                }
            } else if (roster.passive == 0) {
                return team;
            }
        }
    }

    return 0;
}

std::int32_t peek_next_turn_team(Manager& manager, MatchState& match) {
    ManagerTurnBlock& turn = manager.turn;
    turn.saved_cursors = turn.cursors;
    const std::int32_t team = next_turn_team(manager, match);
    turn.cursors = turn.saved_cursors;
    return team;
}

std::int32_t peek_next_turn_team_keeping_spawn(Manager& manager, MatchState& match) {
    const TurnCursors cursors = manager.turn.cursors;
    const std::uint32_t awaiting = match.data.teams.worm_awaiting_spawn;
    const std::int32_t team = next_turn_team(manager, match);
    match.data.teams.worm_awaiting_spawn = awaiting;
    manager.turn.cursors = cursors;
    return team;
}

void start_turn(Manager& manager, MatchDelivery& delivery, std::int32_t team) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    const Settings& settings = match.settings;

    // The turn counts and the game log's line are statistics. Over a
    // network the session sends what it holds.
    if (match.setup.network) {
        delivery.emit(SessionDrain{});
    }

    match.data.random.event_this_turn = 0;
    delivery.emit(MusicTurnStarted{});
    turn.team = static_cast<std::uint32_t>(team);
    // WA.exe sends NEXT_WORM, TURN_STARTS and TURN_STARTED from one buffer;
    // no handler writes into it, so each is sent with its own words, the same.
    send_registered(delivery, team, RegistryKind::TEAM, NextWorm{.team = team});
    turn.shot_ended_turn = 0;
    turn.timer_warning_played = 0;
    const std::int32_t turn_ms = 1000 * settings.turn_seconds;
    turn.turn_time_left_ms = turn_ms;
    turn.smoothed_turn_time_ms = static_cast<std::uint32_t>(turn_ms);

    if (!settings.round_time_exact) {
        turn.round_time_left_ms = turn.round_time_left_ms + 999 - (turn.round_time_left_ms + 999) % 1000;
    }

    turn.retreat_expired = 0;
    turn.retreat_active = 0;
    turn.retreat_time_ms = 0;
    turn.retreat_time_total_ms = 1000u * settings.retreat_seconds;

    // The turn's worm may be chosen when the scheme allows it, not after
    // sudden death has begun if the scheme says so, and only from a team with
    // two worms standing.
    FrameBlock& frame = match.data.frame;

    if (settings.rules().worm_select_past_sudden_death()) {
        frame.worm_select = settings.worm_select == WormSelect::CHOSEN ? 1 : 0;
    } else {
        frame.worm_select = settings.worm_select == WormSelect::CHOSEN && (match.transient.sudden_death_begun == 0 ||
                                                                           !settings.worm_select_until_sudden_death)
                                ? 1
                                : 0;
    }

    if (settings.rules().worm_select_needs_two_worms() && frame.worm_select != 0) {
        const auto count =
            static_cast<std::uint8_t>(settings.roster[static_cast<std::size_t>(turn.team - 1)].worm_count);
        const TeamRecord& record = team_record(match, turn.team);
        std::int32_t standing = 0;
        for (std::size_t worm = 0; worm < count; ++worm) {
            if (worm >= record.worms.size()) {
                match.unported.note("a roster worm count past the eight worms");
                break;
            }

            if (record.worms[worm].health > 0) {
                ++standing;
            }
        }

        if (count < 1 || standing < 2) {
            frame.worm_select = 0;
        }
    }

    send_manager(delivery, TurnStarts{.team = team});

    if (match.data.random.game_state == GameState::FAULT) {
        return;
    }

    send_manager(delivery, TurnStarted{.team = team});
    take_active_worm(manager, delivery);
    manager.frame.panel_target = math::Fixed::ONE_RAW;
    turn.timer_target = math::Fixed::ONE_RAW;

    if (worm_record(match, turn.team, turn.worm).control_state != WormState::AWAITING_SPAWN) {
        const ObjectId worm =
            find_worm(delivery.objects(), static_cast<std::int32_t>(turn.team), static_cast<std::int32_t>(turn.worm));
        std::int32_t worm_x = 0;
        bool found = false;
        if (worm != NO_OBJECT) {
            delivery.call(worm, [&](auto& object, MatchDelivery&) {
                if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
                    worm_x = object.entity.block.x.raw();
                    found = true;
                }
            });
        }

        if (found) {
            change_wind(delivery, worm_x);
        }
    }

    if (turn.round_time_left_ms != 0 && turn.round_time_left_ms / 1000 < 180) {
        say_random_line(delivery, MATCH_LINE, ROUND_ENDING_LIST);
    }

    static_cast<void>(WIND_LINE_LIST);
    match.data.teams.turn_kills = 0;
    match.data.teams.teams[0].previous_alliance_group = 0;  // the turn's damage
    turn.last_worm = turn.worm;
    turn.last_team = turn.team;
    turn.speech_team = turn.team;

    if (worm_record(match, turn.team, turn.worm).control_state == WormState::AWAITING_SPAWN) {
        turn.turn_time_left_ms = 10000;
    }

    frame.movement_speed = 1;
    frame.gravity_percent = 100;
    match.transient.replay_wanted = 0;
    TurnSync& sync = match.transient.sync;
    sync.ready = 0;
    sync.snapshot_taken = 0;
    sync.replay_requested = 0;
    sync.replaying = 0;
    sync.replay_slowdown_over = 0;
    team_record(match, turn.team).flags &= ~0x17u;
    turn.turn_time_doublings = 0;
    turn.crate_shower_started = 0;
    turn.animated_value = team_record(match, turn.team).hud_figure;
    turn.animated_value_target = turn.animated_value;
    sync.computer_turn = settings.roster[static_cast<std::size_t>(turn.team - 1)].player < 0 ? 1 : 0;

    if (turn.cursors.placing_worms == 0) {
        ++turn.turn_number;
    }

    frame.turn_team = turn.team;

    if (!worm_awaits_placement(match)) {
        turn.setup_queue_call_pending = 0;
    }

    // Under WORMHEAD's realtime rule every other team plays too.
    start_realtime_turns(manager, delivery);
}

}  // namespace wh::sim
