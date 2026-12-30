// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/round_gate.hh>

#include <manager/turn.hh>
#include <match/object_random.hh>
#include <teams/team_records.hh>
#include <turn/team_turn_policy.hh>
#include <turn/turn_flow_policy.hh>
#include <turn/turn_policy.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/checksum/sync_hash.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/match/placement.hh>
#include <wh/sim/messages/round_messages.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>
#include <vector>

namespace wh::sim {

namespace {

// The team whose turn is next when it places a worm; 0 when every team plays.
std::uint8_t next_placing_team(Manager& manager, MatchState& match) {
    return worm_awaits_placement(match) ? static_cast<std::uint8_t>(peek_next_turn_team_keeping_spawn(manager, match))
                                        : std::uint8_t{0};
}

}  // namespace

bool rounds_gated(const MatchState& match) {
    // A recording of two players or more is of a match over a network, as in
    // surrender_absent_teams.
    const bool online = match.settings.plays_recording ? match.settings.participant_count > 1 : match.setup.network;
    return online && simultaneous_active(match) && immediate_turn_end(match);
}

bool round_waiting(const MatchState& match) { return match.round_gate.phase == RoundGatePhase::WAITING; }

Command open_round(std::uint8_t teams) {
    return {.id = MessageId::OPEN_ROUND, .payload = {teams}, .size = sizeof(OpenRound)};
}

Command turn_time_up(std::int32_t team) {
    return {.id = MessageId::TURN_TIME_UP, .payload = {team}, .size = sizeof(TurnTimeUp)};
}

bool team_in_play(const MatchState& match, std::uint32_t team) {
    if (team < 1 || team > SIMULTANEOUS_TEAM_SLOTS || team > match.data.teams.team_count) {
        return false;
    }

    const TeamRecord& record = match.data.teams.teams[team - 1];
    if (record.eliminated != 0 || record.worm_count <= 0 || match.settings.roster[team - 1].passive != 0) {
        return false;
    }

    const auto count =
        static_cast<std::size_t>(std::clamp(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size())));
    std::uint32_t health = 0;

    for (std::size_t worm = 0; worm < count; ++worm) {
        health += static_cast<std::uint32_t>(record.worms[worm].health);
    }

    return static_cast<std::int32_t>(health) > 0;
}

std::uint32_t round_team(const MatchState& match, std::int32_t player) {
    const std::uint32_t placing = match.round_gate.placing_team;
    for (std::uint32_t team = 1; team <= SIMULTANEOUS_TEAM_SLOTS; ++team) {
        if (match.settings.roster[team - 1].player == player && (placing == 0 || placing == team) &&
            team_in_play(match, team)) {
            return team;
        }
    }

    return 0;
}

std::optional<std::int32_t> round_time_left_ms(const MatchState& match, std::uint32_t team) {
    const ManagerTurnBlock& turn = match.objects.get<Manager>(match.objects.root()).turn;
    if (simultaneous_plays(match, team)) {
        const SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
        if (simultaneous_clock_shown(match, team)) {
            return team_turn.time_left_ms;
        }

        return team_turn.retreat_time_ms != 0 ? std::optional(static_cast<std::int32_t>(team_turn.retreat_time_ms))
                                              : std::nullopt;
    }

    if (team == 0 || match.data.frame.turn_team != team) {
        return std::nullopt;
    }

    return turn.retreat_time_ms != 0 ? static_cast<std::int32_t>(turn.retreat_time_ms) : turn.turn_time_left_ms;
}

std::uint32_t round_most_frames(const Settings& settings) {
    constexpr std::uint32_t ENDLESS_TURN_SECONDS = 0x8000;
    // A round without a time limit still ends, for the players who wait.
    constexpr std::uint32_t MOST_ENDLESS_SECONDS = 180;
    constexpr std::uint32_t PLACEMENT_SECONDS = MANUAL_PLACEMENT_TIME_MS / 1000;
    constexpr std::uint32_t TURNS_WITH_EXTRA_TIME = 4;
    constexpr std::uint32_t RETREATS_WITH_EXTRA_TIME = 2;
    constexpr std::uint32_t SHOT_SECONDS = 10;

    const std::uint32_t turn = settings.turn_seconds >= ENDLESS_TURN_SECONDS
                                   ? MOST_ENDLESS_SECONDS
                                   : std::max(PLACEMENT_SECONDS, TURNS_WITH_EXTRA_TIME * settings.turn_seconds);
    const std::uint32_t retreat = std::max(settings.retreat_seconds, settings.min_retreat_seconds);
    return (settings.ready_seconds + turn + RETREATS_WITH_EXTRA_TIME * retreat + SHOT_SECONDS) *
           static_cast<std::uint32_t>(FRAMES_A_SECOND);
}

std::uint32_t round_longest_frames(const Settings& settings) {
    constexpr std::uint32_t LAST_SHOT_SECONDS = 60;
    return round_most_frames(settings) + LAST_SHOT_SECONDS * static_cast<std::uint32_t>(FRAMES_A_SECOND);
}

namespace {

// An alliance's teams that play the round divide its stock: each player's
// round team, by the roster at OPEN_ROUND, before a player who left while
// recording surrenders in the play-out. Manual placements spend no combat
// rounds.
void share_round_stock(MatchState& match, std::uint32_t round) {
    auto& inventories = match.data.teams.inventories;
    auto& shares = match.round_gate.shares;
    for (std::size_t alliance = 0; alliance < inventories.size(); ++alliance) {
        std::array<std::uint32_t, SIMULTANEOUS_TEAM_SLOTS> playing{};
        std::array<std::uint32_t, SIMULTANEOUS_TEAM_SLOTS> idle{};
        std::uint32_t size = 0;
        std::uint32_t idle_size = 0;
        for (std::uint32_t team = 1; team <= playing.size(); ++team) {
            if (!team_in_play(match, team) || !std::cmp_equal(alliance_of(match, team), alliance)) {
                continue;
            }

            if (round_team(match, match.settings.roster[team - 1].player) == team) {
                playing[size++] = team;
            } else {
                idle[idle_size++] = team;
            }
        }

        // A team without allies plays from the alliance's stock.
        if (size == 0 || size + idle_size < 2) {
            continue;
        }

        // A player's other team begins a turn too, on a stage and in the
        // play-out, and must not use what the playing teams record with.
        for (std::uint32_t index = 0; index < idle_size; ++index) {
            shares[idle[index] - 1].emplace();
        }

        // Every stage sees the same teams here. The first spare shot goes
        // to the next of them each round. Weapon delays stay with the
        // alliance.
        auto& stock = inventories[alliance].counts;
        for (std::uint32_t offset = 0; offset < size; ++offset) {
            const std::uint32_t team = playing[(round + offset) % size];
            auto& share = shares[team - 1].emplace();
            for (std::size_t weapon = 0; weapon < stock.size(); ++weapon) {
                const std::int32_t count = stock[weapon];
                const auto teams = static_cast<std::int32_t>(size);
                share[weapon] =
                    count < 0 ? count : count / teams + (static_cast<std::int32_t>(offset) < count % teams ? 1 : 0);
            }
        }

        stock.fill(0);
    }
}

}  // namespace

WeaponCounts alliance_stock(const MatchState& match, std::size_t alliance) {
    WeaponCounts stock = match.data.teams.inventories.at(alliance).counts;
    for (std::uint32_t team = 1; team <= SIMULTANEOUS_TEAM_SLOTS; ++team) {
        const auto& share = match.round_gate.shares[team - 1];
        if (!share || !std::cmp_equal(alliance_of(match, team), alliance)) {
            continue;
        }

        for (std::size_t weapon = 0; weapon < stock.size(); ++weapon) {
            const std::int32_t left = (*share)[weapon];
            stock[weapon] = stock[weapon] < 0 || left < 0 ? -1 : math::wrapping_add(stock[weapon], left);
        }
    }

    return stock;
}

void return_alliance_stock(MatchState& match, std::size_t alliance) {
    match.data.teams.inventories[alliance].counts = alliance_stock(match, alliance);
    for (std::uint32_t team = 1; team <= SIMULTANEOUS_TEAM_SLOTS; ++team) {
        auto& share = match.round_gate.shares[team - 1];
        if (share && std::cmp_equal(alliance_of(match, team), alliance)) {
            share.reset();
        }
    }
}

void return_round_stock(MatchState& match) {
    for (std::uint32_t team = 1; team <= SIMULTANEOUS_TEAM_SLOTS; ++team) {
        if (match.round_gate.shares[team - 1]) {
            return_alliance_stock(match, static_cast<std::size_t>(alliance_of(match, team)));
        }
    }

    match.round_gate.showers = {};
}

void wait_for_round(Manager& manager, MatchState& match) {
    // An opening cancelled before the turn started has no last turn to
    // return its shares.
    return_round_stock(match);
    match.round_gate = {.phase = RoundGatePhase::WAITING, .placing_team = next_placing_team(manager, match)};
}

bool pass_round_gate(Manager& manager, MatchState& match) {
    if (next_placing_team(manager, match) != match.round_gate.placing_team) {
        wait_for_round(manager, match);
        return false;
    }

    match.round_gate.phase = RoundGatePhase::PASSED;
    give_objects_random(match);
    return true;
}

void run_round_time(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!rounds_gated(match) || match.round_gate.phase != RoundGatePhase::PASSED) {
        return;
    }

    ++match.round_gate.frames;
    if (round_overdue(match) && match.data.frame.turn_team != 0) {
        turn_policy(match).flow().end_turn(manager, delivery);
        manager.turn.turn_end_phase = 1;
    }
}

bool round_overdue(const MatchState& match) {
    return rounds_gated(match) && match.round_gate.frames > round_longest_frames(match.settings);
}

void receive_open_round(MatchState& match, const Message& message) {
    if (round_waiting(match)) {
        if (match.round_gate.placing_team == 0) {
            const Manager& manager = match.objects.get<Manager>(match.objects.root());
            share_round_stock(match, static_cast<std::uint32_t>(manager.turn.turn_number));
        }
        match.round_gate.phase = RoundGatePhase::OPENING;
        match.round_gate.teams = static_cast<std::uint8_t>(decode<OpenRound>(message).teams & ALL_ROUND_TEAMS);
    }
}

void receive_turn_time_up(Manager& manager, MatchState& match, const Message& message) {
    const std::int32_t word = decode<TurnTimeUp>(message).team;
    if (!rounds_gated(match) || word < 1 || std::cmp_greater(word, SIMULTANEOUS_TEAM_SLOTS)) {
        return;
    }

    const auto team = static_cast<std::uint32_t>(word);
    ManagerTurnBlock& turn = manager.turn;
    if (simultaneous_turn(match) ? !simultaneous_plays(match, team) : turn.team != team) {
        return;
    }

    const TeamTurnPolicy& policy = turn_policy(match).teams();
    policy.turn_time_left_ms(match, turn, team) = 0;
    policy.hold_turn_time(match, turn, team, false);
}

std::uint32_t round_gate_checksum(const MatchState& match) {
    if (!rounds_gated(match)) {
        return 0;
    }

    const RoundGate& gate = match.round_gate;
    std::vector<std::uint8_t> bytes{static_cast<std::uint8_t>(gate.phase), gate.teams, gate.placing_team};
    constexpr std::uint32_t BYTE_BITS = 8;
    constexpr std::uint32_t WORD_BITS = 32;
    const auto word = [&](std::uint32_t value) {
        for (std::uint32_t shift = 0; shift < WORD_BITS; shift += BYTE_BITS) {
            bytes.push_back(static_cast<std::uint8_t>(value >> shift));
        }
    };
    word(gate.frames);
    for (const auto& share : gate.shares) {
        bytes.push_back(share ? 1 : 0);
        if (share) {
            for (const std::int32_t count : *share) {
                word(static_cast<std::uint32_t>(count));
            }
        }
    }
    for (const RoundShower& shower : gate.showers) {
        bytes.push_back(shower.started ? 1 : 0);
        word(shower.left);
        word(static_cast<std::uint32_t>(shower.timer_ms));
    }

    return hash_bytes(bytes);
}

}  // namespace wh::sim
