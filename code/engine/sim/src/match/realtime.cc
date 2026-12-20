// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/realtime.hh>

#include <manager/turn.hh>
#include <match/draws.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <teams/team_records.hh>
#include <world/entities.hh>
#include <worms/worm.hh>

#include <wh/math/random.hh>
#include <wh/sim/checksum/sync_hash.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/messages/worm_message.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/worm_state.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>

namespace wh::sim {

namespace {

std::uint32_t team_count(const MatchState& match) {
    return std::min<std::uint32_t>(match.data.teams.team_count, REALTIME_TEAM_SLOTS);
}

std::uint8_t team_bit(std::uint32_t team) { return static_cast<std::uint8_t>(1U << (team - 1)); }

// The players realtime_players has a bit for.
constexpr std::uint32_t PLAYER_BITS = 32;

// Spreads the teams' seeds over the generator's states: the golden ratio's
// 32-bit fraction, so no two teams start their streams close together.
constexpr std::uint32_t TEAM_SEED_SPREAD = 0x9E3779B9;

// Three bytes and six words, then each team's generator and finish.
constexpr std::size_t CHECKSUM_BYTES = 3 + (4 * (6 + 2 * REALTIME_TEAM_SLOTS));

// A team the turn's scheduler could give a turn: not out, with
// worms and health, and not passive.
bool in_play(const MatchState& match, std::uint32_t team) {
    const TeamRecord& record = match.data.teams.teams[team - 1];
    if (record.eliminated != 0 || record.worm_count <= 0 ||
        match.settings.roster[static_cast<std::size_t>(team - 1)].passive != 0) {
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

// A worm still in the match: one with health that is neither drowning nor
// dead. Only such a worm finishes a race.
bool standing(const MatchState& match, const Worm& worm) {
    const std::uint32_t team = worm.block.team;
    const std::uint32_t slot = worm.block.slot;
    if (team < 1 || team > REALTIME_TEAM_SLOTS || slot < 1 || slot > match.data.teams.teams[team - 1].worms.size()) {
        return false;
    }

    const WormRecord& record = match.data.teams.teams[team - 1].worms[slot - 1];
    return record.health > 0 && record.control_state != WormState::DROWNING && record.control_state != WormState::DEAD;
}

void end_peer(MatchDelivery& delivery, std::uint32_t team) {
    const auto number = static_cast<std::int32_t>(team);
    send_manager(delivery, TurnEnds{.team = number});
    send_manager(delivery, WormTurnOver{.team = number});
    send_manager(delivery, RetreatEnds{.team = number});
}

bool can_play(const WormRecord& worm) {
    return worm.health > 0 && worm.control_state != WormState::DROWNING && worm.control_state != WormState::DEAD;
}

bool take_over_with_spare(MatchDelivery& delivery, std::int32_t team, const TeamRecord& record) {
    const auto count =
        static_cast<std::size_t>(std::clamp(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size())));
    for (std::size_t index = 0; index < count; ++index) {
        const WormRecord& spare = record.worms[index];
        if (!can_play(spare)) {
            continue;
        }

        const auto slot = static_cast<std::int32_t>(index + 1);
        if (const ObjectId worm = find_worm(delivery.objects(), team, slot); worm != NO_OBJECT) {
            send_registered(delivery, team, RegistryKind::TEAM, SwitchWorm{.team = team, .worm = slot});
            send_to(delivery, worm, TurnStarted{.team = team});
            return true;
        }
    }

    return false;
}

}  // namespace

bool realtime_active(const MatchState& match) {
    return match.realtime.has_value() && match.settings.rules().wormhead();
}

bool realtime_race(const MatchState& match) {
    return realtime_active(match) && match.realtime.value().rule.mode == RealtimeMode::RACE;
}

bool race_turn(const MatchState& match) {
    if (!realtime_race(match)) {
        return false;
    }

    const ManagerTurnBlock& turn = match.objects.get<Manager>(match.objects.root()).turn;
    return turn.team != 0 && turn.cursors.placing_worms == 0;
}

bool realtime_keeps_turn(const MatchState& match) { return race_turn(match); }

void enable_realtime(MatchState& match, const RealtimeRule& rule) {
    match.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    RealtimeState& state = match.realtime.emplace();
    state.rule = rule;

    for (std::uint32_t team = 1; team <= REALTIME_TEAM_SLOTS; ++team) {
        math::Lcg seed(match.data.random.match_random ^ (TEAM_SEED_SPREAD * team));
        state.team_random[team - 1] = seed.next();
    }
}

std::uint32_t draw_team_random(MatchState& match, std::uint32_t team) {
    if (!realtime_active(match) || team < 1 || team > REALTIME_TEAM_SLOTS) {
        return draw_match_random(match);
    }

    std::uint32_t& state = match.realtime.value().team_random[team - 1];
    math::MatchRandom random(state);
    const std::uint32_t value = random.next(match.data.frame.frame);
    state = random.state();
    return value;
}

bool realtime_plays(const MatchState& match, std::uint32_t team) {
    if (team == 0) {
        return false;
    }

    if (team == match.data.frame.turn_team) {
        return true;
    }

    return realtime_active(match) && team <= REALTIME_TEAM_SLOTS &&
           (match.realtime.value().playing & team_bit(team)) != 0;
}

bool realtime_turn(const MatchState& match) { return realtime_active(match) && match.realtime.value().playing != 0; }

bool may_choose_worm(const MatchState& match, std::uint32_t team) {
    if (!realtime_turn(match) || team == match.data.frame.turn_team) {
        return match.data.frame.worm_select != 0;
    }

    return team > 0 && team <= REALTIME_TEAM_SLOTS && (match.realtime.value().choosing_worm & team_bit(team)) != 0;
}

void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) {
    if (!realtime_turn(match) || team == match.data.frame.turn_team) {
        match.data.frame.worm_select = allowed ? 1 : 0;
    } else if (realtime_plays(match, team)) {
        const std::uint8_t bit = team_bit(team);
        std::uint8_t& choosing = match.realtime.value().choosing_worm;
        choosing = static_cast<std::uint8_t>(allowed ? choosing | bit : choosing & ~bit);
    }
}

std::uint32_t realtime_players(const MatchState& match) {
    if (!realtime_turn(match)) {
        return 0;
    }

    std::uint32_t players = 0;

    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        const auto player = static_cast<std::uint32_t>(match.data.teams.teams[team - 1].player);
        if (realtime_plays(match, team) && player < PLAYER_BITS) {
            players |= 1U << player;
        }
    }

    return players;
}

void start_realtime_turns(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!realtime_active(match)) {
        return;
    }

    RealtimeState& state = match.realtime.value();
    state.playing = 0;
    state.choosing_worm = 0;
    const ManagerTurnBlock& turn = manager.turn;
    if (turn.team == 0 || turn.cursors.placing_worms != 0 || match.data.random.game_state == GameState::FAULT) {
        return;
    }

    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        if (team == turn.team || !in_play(match, team)) {
            continue;
        }

        const auto number = static_cast<std::int32_t>(team);
        state.playing = static_cast<std::uint8_t>(state.playing | team_bit(team));
        set_worm_choice(match, team, starts_with_worm_choice(match, team));
        send_registered(delivery, number, RegistryKind::TEAM, NextWorm{.team = number});
        send_manager(delivery, TurnStarts{.team = number});

        // A team without its worm's object stops the match, as the holder's
        // does.
        if (match.data.random.game_state == GameState::FAULT) {
            state.playing = static_cast<std::uint8_t>(state.playing & ~team_bit(team));
            state.choosing_worm = static_cast<std::uint8_t>(state.choosing_worm & ~team_bit(team));
            return;
        }

        send_manager(delivery, TurnStarted{.team = number});
    }
}

void end_realtime_turns(MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!realtime_active(match)) {
        return;
    }

    const std::uint8_t playing = match.realtime.value().playing;
    match.realtime.value().playing = 0;
    match.realtime.value().choosing_worm = 0;

    for (std::uint32_t team = 1; team <= REALTIME_TEAM_SLOTS; ++team) {
        if ((playing & team_bit(team)) == 0) {
            continue;
        }

        end_peer(delivery, team);
    }
}

void keep_racers_playing(MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    RealtimeState& state = match.realtime.value();
    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        const std::uint8_t bit = team_bit(team);
        if ((state.playing & bit) == 0) {
            continue;
        }

        const TeamRecord& record = team_record(match, team);
        const auto number = static_cast<std::int32_t>(team);
        const auto active = static_cast<std::size_t>(record.active_worm);
        const bool active_plays =
            record.active_worm >= 1 && active <= record.worms.size() && can_play(record.worms[active - 1]);
        if (in_play(match, team)) {
            if (active_plays || take_over_with_spare(delivery, number, record)) {
                continue;
            }
        }

        state.playing = static_cast<std::uint8_t>(state.playing & ~bit);
        state.choosing_worm = static_cast<std::uint8_t>(state.choosing_worm & ~bit);
        const auto held_physics = match.data.frame.physics_countdown;
        end_peer(delivery, team);
        // A racer leaving does not pause the others' physics.
        match.data.frame.physics_countdown = held_physics;
    }
}

bool finish_race(MatchState& match) {
    if (!race_turn(match) || !match.realtime.value().rule.finish) {
        return false;
    }

    RealtimeState& state = match.realtime.value();
    if (state.winner != 0) {
        return false;
    }

    const FinishZone& zone = state.rule.finish.value();
    const std::uint32_t step = match.data.frame.frame + 1;

    for (const ObjectId id : match.world.entities.slots()) {
        const auto* const node = match.objects.find(id);
        const auto* const worm = node == nullptr || node->removed ? nullptr : std::get_if<Worm>(&node->kind);
        if (worm == nullptr || !standing(match, *worm)) {
            continue;
        }

        const std::uint32_t team = worm->block.team;
        if (!realtime_plays(match, team) || !in_play(match, team)) {
            continue;
        }

        const EntityBlock& entity = worm->entity.block;
        if (state.finished[team - 1] == 0 && contains(zone, entity.x.whole(), entity.y.whole())) {
            state.finished[team - 1] = step;
        }
    }

    // The first team to finish this frame, in team order.
    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        if (state.finished[team - 1] == step) {
            state.winner = team;
            break;
        }
    }

    if (state.winner == 0) {
        return false;
    }

    for (std::uint32_t team = 1; team <= team_count(match); ++team) {
        if (team != state.winner) {
            match.data.teams.teams[team - 1].eliminated = 1;
        }
    }

    return true;
}

std::uint32_t realtime_checksum(const MatchState& match) {
    if (!realtime_active(match)) {
        return 0;
    }

    const RealtimeState& state = match.realtime.value();
    std::vector<std::uint8_t> bytes{static_cast<std::uint8_t>(state.rule.mode), state.playing, state.choosing_worm};
    bytes.reserve(CHECKSUM_BYTES);
    const auto put = [&](std::uint32_t word) {
        for (std::size_t byte = 0; byte < 4; ++byte) {
            bytes.push_back(static_cast<std::uint8_t>(word >> (8 * byte)));
        }
    };
    const FinishZone zone = state.rule.finish.value_or(FinishZone{});
    put(state.rule.finish ? 1 : 0);
    put(static_cast<std::uint32_t>(zone.left));
    put(static_cast<std::uint32_t>(zone.top));
    put(static_cast<std::uint32_t>(zone.right));
    put(static_cast<std::uint32_t>(zone.bottom));
    put(state.winner);

    for (std::size_t team = 0; team < REALTIME_TEAM_SLOTS; ++team) {
        put(state.team_random[team]);
        put(state.finished[team]);
    }

    return hash_bytes(bytes);
}

}  // namespace wh::sim
