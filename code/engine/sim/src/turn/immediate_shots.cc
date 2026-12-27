// SPDX-License-Identifier: GPL-3.0-or-later
#include <turn/immediate_shots.hh>

#include <match/simultaneous_turns.hh>
#include <teams/team_records.hh>

#include <wh/sim/checksum/sync_hash.hh>

#include <algorithm>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace wh::sim {

namespace {

ImmediateShotTurn* open_turn(MatchState& match, std::uint32_t team, std::uint32_t worm) {
    auto& turns = match.immediate_shots.turns;
    const auto turn = std::ranges::find_if(turns, [=](const ImmediateShotTurn& candidate) {
        return !candidate.closed && candidate.team == team && candidate.worm == worm;
    });
    return turn == turns.end() ? nullptr : &*turn;
}

template <typename Match>
auto source(Match& match) {
    using Turn = decltype(&match.immediate_shots.turns.front());
    using Shot = decltype(&match.immediate_shots.turns.front().shots.front());
    if (match.immediate_shot_in_scope != 0) {
        for (auto& turn : match.immediate_shots.turns) {
            for (auto& shot : turn.shots) {
                if (shot.id == match.immediate_shot_in_scope) {
                    return std::pair<Turn, Shot>{&turn, &shot};
                }
            }
        }
    }

    return std::pair<Turn, Shot>{nullptr, nullptr};
}

std::uint32_t object_shot(const MatchState& match, ObjectId object) {
    for (const auto& turn : match.immediate_shots.turns) {
        for (const auto& shot : turn.shots) {
            if (std::ranges::find(shot.objects, object) != shot.objects.end()) {
                return shot.id;
            }
        }
    }

    return 0;
}

void index_objects(const MatchState& match, ObjectId object, std::map<ObjectId, ObjectId>& indices) {
    indices.emplace(object, ObjectId{static_cast<std::uint32_t>(indices.size() + 1)});
    for (const ObjectId child : match.objects.at(object).children.slots()) {
        if (child != NO_OBJECT) {
            index_objects(match, child, indices);
        }
    }
}

void put_word(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (std::uint32_t shift = 0; shift < 32; shift += 8) {
        bytes.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

}  // namespace

void start_immediate_shot(MatchState& match, std::int32_t team, std::int32_t worm) {
    if (!immediate_turn_end(match) || team < 1 || team > 6 || worm < 1 || worm > 8) {
        return;
    }

    const auto team_number = static_cast<std::uint32_t>(team);
    const auto worm_number = static_cast<std::uint32_t>(worm);
    auto* turn = open_turn(match, team_number, worm_number);
    if (turn == nullptr) {
        turn = &match.immediate_shots.turns.emplace_back(
            ImmediateShotTurn{.team = team_number, .worm = worm_number, .shots = {}});
    }

    turn->shots.push_back(ImmediateShot{.id = match.immediate_shots.next_id++, .objects = {}});
    ++worm_record(match, team_number, worm_number).shots_fired;
}

void keep_immediate_shot_object(MatchState& match, ObjectId object) {
    if (auto* const shot = source(match).second; shot != nullptr) {
        shot->objects.push_back(object);
    }
}

void forget_immediate_shot_object(MatchState& match, ObjectId object) {
    for (auto& turn : match.immediate_shots.turns) {
        for (auto& shot : turn.shots) {
            if (std::erase(shot.objects, object) != 0) {
                return;
            }
        }
    }
}

void transfer_immediate_knockback(MatchState& match, ObjectId worm) {
    forget_immediate_shot_object(match, worm);
    keep_immediate_shot_object(match, worm);
}

void close_immediate_shot_turns(MatchState& match) {
    for (auto& turn : match.immediate_shots.turns) {
        turn.closed = true;
    }

    finish_immediate_shots(match);
}

void finish_immediate_shots(MatchState& match) {
    auto& state = match.immediate_shots;
    for (auto& turn : state.turns) {
        for (auto& shot : turn.shots) {
            std::erase_if(shot.objects, [&](ObjectId object) {
                const auto* node = match.objects.find(object);
                return node == nullptr || node->removed;
            });
        }

        if (turn.closed) {
            std::erase_if(turn.shots, [&](const ImmediateShot& shot) {
                if (!shot.objects.empty() || shot.id == state.rain_shot || shot.id == match.immediate_shot_in_scope) {
                    return false;
                }

                if (!shot.hit) {
                    ++worm_record(match, turn.team, turn.worm).shots_missed;
                }
                return true;
            });
        }
    }

    std::erase_if(state.turns, [](const ImmediateShotTurn& turn) { return turn.closed && turn.shots.empty(); });
}

void finish_immediate_round_shots(MatchState& match) {
    match.immediate_shots.rain_shot = 0;
    for (auto& turn : match.immediate_shots.turns) {
        for (auto& shot : turn.shots) {
            shot.objects.clear();
        }
    }

    close_immediate_shot_turns(match);
}

const ImmediateShotTurn* immediate_damage_source(const MatchState& match) { return source(match).first; }

void record_immediate_shot_damage(MatchState& match, std::uint32_t damage, bool kill) {
    const auto [turn, shot] = source(match);
    if (shot == nullptr) {
        return;
    }

    shot->hit |= damage != 0;
    turn->damage += damage;
    turn->kills += kill ? 1u : 0u;
    auto& worm = worm_record(match, turn->team, turn->worm);
    worm.most_damage_in_a_turn = std::max(worm.most_damage_in_a_turn, static_cast<std::int32_t>(turn->damage));
    worm.most_kills_in_a_turn = std::max(worm.most_kills_in_a_turn, static_cast<std::int32_t>(turn->kills));
}

ImmediateShotScope::ImmediateShotScope(MatchState& match, std::int32_t team, std::int32_t worm)
    : ImmediateShotScope(match, 0u) {
    if (auto* const turn = open_turn(match, static_cast<std::uint32_t>(team), static_cast<std::uint32_t>(worm));
        turn != nullptr) {
        match.immediate_shot_in_scope = turn->shots.back().id;
    }
}

ImmediateShotScope::ImmediateShotScope(MatchState& match, ObjectId object)
    : ImmediateShotScope(match, object_shot(match, object)) {}

ImmediateShotScope::ImmediateShotScope(MatchState& match, std::uint32_t shot)
    : match_(match)
    , previous_(match.immediate_shot_in_scope) {
    match_.immediate_shot_in_scope = shot;
}

ImmediateShotScope::~ImmediateShotScope() { match_.immediate_shot_in_scope = previous_; }

ImmediateShots snapshot_immediate_shots(const MatchState& match) {
    if (!immediate_turn_end(match)) {
        return {};
    }

    auto snapshot = match.immediate_shots;
    if (snapshot.turns.empty()) {
        return snapshot;
    }

    std::map<ObjectId, ObjectId> indices;
    index_objects(match, match.objects.root(), indices);
    for (auto& turn : snapshot.turns) {
        for (auto& shot : turn.shots) {
            std::erase_if(shot.objects, [&](ObjectId object) { return !indices.contains(object); });
            for (auto& object : shot.objects) {
                object = indices.at(object);
            }
            std::ranges::sort(shot.objects);
        }
    }

    return snapshot;
}

std::uint32_t immediate_shots_checksum(const ImmediateShots& snapshot) {
    if (snapshot.next_id == 1) {
        return 0;
    }

    std::vector<std::uint8_t> bytes;
    put_word(bytes, snapshot.next_id);
    put_word(bytes, snapshot.rain_shot);
    put_word(bytes, static_cast<std::uint32_t>(snapshot.turns.size()));
    for (const auto& turn : snapshot.turns) {
        put_word(bytes, turn.team);
        put_word(bytes, turn.worm);
        put_word(bytes, turn.closed ? 1u : 0u);
        put_word(bytes, turn.damage);
        put_word(bytes, turn.kills);
        put_word(bytes, static_cast<std::uint32_t>(turn.shots.size()));
        for (const auto& shot : turn.shots) {
            put_word(bytes, shot.id);
            put_word(bytes, shot.hit ? 1u : 0u);
            put_word(bytes, static_cast<std::uint32_t>(shot.objects.size()));
            for (const ObjectId object : shot.objects) {
                put_word(bytes, object.value);
            }
        }
    }

    return hash_bytes(bytes);
}

}  // namespace wh::sim
