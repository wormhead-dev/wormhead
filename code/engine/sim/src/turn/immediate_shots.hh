// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <match/handlers.hh>

#include <cstdint>

namespace wh::sim {

void start_immediate_shot(MatchState& match, std::int32_t team, std::int32_t worm);
void keep_immediate_shot_object(MatchState& match, ObjectId object);
void forget_immediate_shot_object(MatchState& match, ObjectId object);
// A new effective push replaces the previous source of the worm's fall.
void transfer_immediate_knockback(MatchState& match, ObjectId worm);
void close_immediate_shot_turns(MatchState& match);
void finish_immediate_shots(MatchState& match);
void finish_immediate_round_shots(MatchState& match);

const ImmediateShotTurn* immediate_damage_source(const MatchState& match);
void record_immediate_shot_damage(MatchState& match, std::uint32_t damage, bool kill);

// A launch uses its current shot, while an existing object's effects use
// the particular shot that spawned it.
class ImmediateShotScope {
public:
    ImmediateShotScope(MatchState& match, std::int32_t team, std::int32_t worm);
    ImmediateShotScope(MatchState& match, ObjectId object);
    ImmediateShotScope(MatchState& match, std::uint32_t shot);
    ~ImmediateShotScope();

    ImmediateShotScope(const ImmediateShotScope&) = delete;
    ImmediateShotScope& operator=(const ImmediateShotScope&) = delete;

private:
    MatchState& match_;
    std::uint32_t previous_;
};

// Object IDs are issued anew on reload. Store and hash their indices in the
// stream's tree traversal, which are also the IDs the reader will issue.
ImmediateShots snapshot_immediate_shots(const MatchState& match);
std::uint32_t immediate_shots_checksum(const ImmediateShots& snapshot);

}  // namespace wh::sim
