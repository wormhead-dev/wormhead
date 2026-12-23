// SPDX-License-Identifier: GPL-3.0-or-later
// The turn policy selection, its operation table, and the queued-reaction
// helper the two policies share at the turn's end.
#include <turn/turn_policy.hh>

#include <manager/lines.hh>
#include <teams/team_records.hh>
#include <turn/sequential_turn_policy.hh>
#include <turn/simultaneous_turn_policy.hh>

#include <wh/sim/state/simultaneous_turns.hh>

#include <cstdint>

namespace wh::sim {

namespace {

const TurnPolicy::Ops SEQUENTIAL_OPS{
    .state_checksum = &SequentialTurnPolicy::state_checksum,
    .timer_runs = &SequentialTurnPolicy::timer_runs,
    .start_turn_extension = &SequentialTurnPolicy::start_turn_extension,
    .end_turn = &SequentialTurnPolicy::end_turn,
    .advance_turn = &SequentialTurnPolicy::advance_turn,
    .window_settled = &SequentialTurnPolicy::window_settled,
    .may_choose_worm = &SequentialTurnPolicy::may_choose_worm,
    .set_worm_choice = &SequentialTurnPolicy::set_worm_choice,
    .clear_worm_choice_on_key = &SequentialTurnPolicy::clear_worm_choice_on_key,
    .blocks_action = &SequentialTurnPolicy::blocks_action,
    .blocks_weapon_select = &SequentialTurnPolicy::blocks_weapon_select,
    .weapon_used = &SequentialTurnPolicy::weapon_used,
    .weapon_done = &SequentialTurnPolicy::weapon_done,
    .end_turn_message = &SequentialTurnPolicy::end_turn_message,
    .surrender_has_turn = &SequentialTurnPolicy::surrender_has_turn,
    .finish_surrender = &SequentialTurnPolicy::finish_surrender,
    .next_worm = &SequentialTurnPolicy::next_worm,
    .shot_available = &SequentialTurnPolicy::shot_available,
    .take_reserved_ammo = &SequentialTurnPolicy::take_reserved_ammo,
    .rope_rethrow_starts_new_shot = &SequentialTurnPolicy::rope_rethrow_starts_new_shot,
    .retreat_time_ms = &SequentialTurnPolicy::retreat_time_ms,
    .crate_shower_started = &SequentialTurnPolicy::crate_shower_started,
    .resolve_damage_source = &SequentialTurnPolicy::resolve_damage_source,
    .record_shot_damage = &SequentialTurnPolicy::record_shot_damage,
    .finish_shot_stats = &SequentialTurnPolicy::finish_shot_stats,
    .self_kill_shot_ended = &SequentialTurnPolicy::self_kill_shot_ended,
    .say_queued_reaction = &SequentialTurnPolicy::say_queued_reaction,
    .clear_damage_source = &SequentialTurnPolicy::clear_damage_source,
    .opens_strike_scope = &SequentialTurnPolicy::opens_strike_scope,
    .mine_shot_worm = &SequentialTurnPolicy::mine_shot_worm,
    .begin_attack_binding = &SequentialTurnPolicy::begin_attack_binding,
    .end_attack_binding = &SequentialTurnPolicy::end_attack_binding,
    .begin_attack_scope = &SequentialTurnPolicy::begin_attack_scope,
    .end_attack_scope = &SequentialTurnPolicy::end_attack_scope,
};

const TurnPolicy::Ops SIMULTANEOUS_OPS{
    .state_checksum = &SimultaneousTurnPolicy::state_checksum,
    .timer_runs = &SimultaneousTurnPolicy::timer_runs,
    .start_turn_extension = &SimultaneousTurnPolicy::start_turn_extension,
    .end_turn = &SimultaneousTurnPolicy::end_turn,
    .advance_turn = &SimultaneousTurnPolicy::advance_turn,
    .window_settled = &SimultaneousTurnPolicy::window_settled,
    .may_choose_worm = &SimultaneousTurnPolicy::may_choose_worm,
    .set_worm_choice = &SimultaneousTurnPolicy::set_worm_choice,
    .clear_worm_choice_on_key = &SimultaneousTurnPolicy::clear_worm_choice_on_key,
    .blocks_action = &SimultaneousTurnPolicy::blocks_action,
    .blocks_weapon_select = &SimultaneousTurnPolicy::blocks_weapon_select,
    .weapon_used = &SimultaneousTurnPolicy::weapon_used,
    .weapon_done = &SimultaneousTurnPolicy::weapon_done,
    .end_turn_message = &SimultaneousTurnPolicy::end_turn_message,
    .surrender_has_turn = &SimultaneousTurnPolicy::surrender_has_turn,
    .finish_surrender = &SimultaneousTurnPolicy::finish_surrender,
    .next_worm = &SimultaneousTurnPolicy::next_worm,
    .shot_available = &SimultaneousTurnPolicy::shot_available,
    .take_reserved_ammo = &SimultaneousTurnPolicy::take_reserved_ammo,
    .rope_rethrow_starts_new_shot = &SimultaneousTurnPolicy::rope_rethrow_starts_new_shot,
    .retreat_time_ms = &SimultaneousTurnPolicy::retreat_time_ms,
    .crate_shower_started = &SimultaneousTurnPolicy::crate_shower_started,
    .resolve_damage_source = &SimultaneousTurnPolicy::resolve_damage_source,
    .record_shot_damage = &SimultaneousTurnPolicy::record_shot_damage,
    .finish_shot_stats = &SimultaneousTurnPolicy::finish_shot_stats,
    .self_kill_shot_ended = &SimultaneousTurnPolicy::self_kill_shot_ended,
    .say_queued_reaction = &SimultaneousTurnPolicy::say_queued_reaction,
    .clear_damage_source = &SimultaneousTurnPolicy::clear_damage_source,
    .opens_strike_scope = &SimultaneousTurnPolicy::opens_strike_scope,
    .mine_shot_worm = &SimultaneousTurnPolicy::mine_shot_worm,
    .begin_attack_binding = &SimultaneousTurnPolicy::begin_attack_binding,
    .end_attack_binding = &SimultaneousTurnPolicy::end_attack_binding,
    .begin_attack_scope = &SimultaneousTurnPolicy::begin_attack_scope,
    .end_attack_scope = &SimultaneousTurnPolicy::end_attack_scope,
};

}  // namespace

TurnPolicy::TurnPolicy(const Ops& ops) : ops_(&ops) {}

std::uint32_t TurnPolicy::state_checksum(const MatchState& match) const { return ops_->state_checksum(match); }

bool TurnPolicy::timer_runs(MatchState& match, const ManagerTurnBlock& turn) const {
    return ops_->timer_runs(match, turn);
}

void TurnPolicy::start_turn_extension(Manager& manager, MatchDelivery& delivery) const {
    ops_->start_turn_extension(manager, delivery);
}

void TurnPolicy::end_turn(Manager& manager, MatchDelivery& delivery) const { ops_->end_turn(manager, delivery); }

void TurnPolicy::advance_turn(Manager& manager, MatchDelivery& delivery) const {
    ops_->advance_turn(manager, delivery);
}

bool TurnPolicy::window_settled(const MatchState& match) const { return ops_->window_settled(match); }

bool TurnPolicy::may_choose_worm(const MatchState& match, std::uint32_t team) const {
    return ops_->may_choose_worm(match, team);
}

void TurnPolicy::set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) const {
    ops_->set_worm_choice(match, team, allowed);
}

void TurnPolicy::clear_worm_choice_on_key(MatchState& match, std::uint32_t team) const {
    ops_->clear_worm_choice_on_key(match, team);
}

bool TurnPolicy::blocks_action(MatchState& match, std::uint32_t team, MessageId id) const {
    return ops_->blocks_action(match, team, id);
}

bool TurnPolicy::blocks_weapon_select(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team) const {
    return ops_->blocks_weapon_select(match, turn, team);
}

void TurnPolicy::weapon_used(Manager& manager, const Message& message, MatchDelivery& delivery) const {
    ops_->weapon_used(manager, message, delivery);
}

void TurnPolicy::weapon_done(Manager& manager, const Message& message, MatchDelivery& delivery) const {
    ops_->weapon_done(manager, message, delivery);
}

void TurnPolicy::end_turn_message(Manager& manager, const Message& message, MatchDelivery& delivery) const {
    ops_->end_turn_message(manager, message, delivery);
}

bool TurnPolicy::surrender_has_turn(const MatchState& match, const ManagerTurnBlock& turn, std::int32_t team) const {
    return ops_->surrender_has_turn(match, turn, team);
}

void TurnPolicy::finish_surrender(Manager& manager, MatchDelivery& delivery, std::int32_t team) const {
    ops_->finish_surrender(manager, delivery, team);
}

void TurnPolicy::next_worm(Manager& manager, const Message& message, MatchDelivery& delivery) const {
    ops_->next_worm(manager, message, delivery);
}

bool TurnPolicy::shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon,
                                bool repeat_shot) const {
    return ops_->shot_available(match, team, weapon, repeat_shot);
}

bool TurnPolicy::take_reserved_ammo(MatchState& match, std::uint32_t team) const {
    return ops_->take_reserved_ammo(match, team);
}

bool TurnPolicy::rope_rethrow_starts_new_shot(const MatchState& match) const {
    return ops_->rope_rethrow_starts_new_shot(match);
}

std::uint32_t& TurnPolicy::retreat_time_ms(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team) const {
    return ops_->retreat_time_ms(match, turn, team);
}

void TurnPolicy::crate_shower_started(MatchState& match, std::uint32_t team) const {
    ops_->crate_shower_started(match, team);
}

void TurnPolicy::resolve_damage_source(const MatchState& match, const ManagerTurnBlock& turn,
                                       std::int32_t& shooter_team, std::int32_t& shooter_worm,
                                       bool& environmental) const {
    ops_->resolve_damage_source(match, turn, shooter_team, shooter_worm, environmental);
}

void TurnPolicy::record_shot_damage(MatchState& match, const ManagerTurnBlock& turn, std::uint32_t shooter_team,
                                    std::uint32_t shooter_worm, std::uint32_t damage, bool kill,
                                    bool environmental) const {
    ops_->record_shot_damage(match, turn, shooter_team, shooter_worm, damage, kill, environmental);
}

void TurnPolicy::finish_shot_stats(MatchState& match) const { ops_->finish_shot_stats(match); }

bool TurnPolicy::self_kill_shot_ended(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team) const {
    return ops_->self_kill_shot_ended(match, turn, team);
}

bool TurnPolicy::say_queued_reaction(Manager& manager, MatchDelivery& delivery) const {
    return ops_->say_queued_reaction(manager, delivery);
}

void TurnPolicy::clear_damage_source(MatchState& match) const { ops_->clear_damage_source(match); }

bool TurnPolicy::opens_strike_scope(const MatchState& match) const { return ops_->opens_strike_scope(match); }

std::uint32_t TurnPolicy::mine_shot_worm(const MatchState& match, const MineBlock& mine) const {
    return ops_->mine_shot_worm(match, mine);
}

void TurnPolicy::begin_attack_binding(MatchState& match, AttackBindingState& state, std::uint32_t worm,
                                      bool environmental, std::int32_t source_team, bool preserve) const {
    ops_->begin_attack_binding(match, state, worm, environmental, source_team, preserve);
}

void TurnPolicy::end_attack_binding(MatchState& match, const AttackBindingState& state) const {
    ops_->end_attack_binding(match, state);
}

void TurnPolicy::begin_attack_scope(MatchState& match, AttackScopeState& state, std::int32_t team) const {
    ops_->begin_attack_scope(match, state, team);
}

void TurnPolicy::end_attack_scope(MatchState& match, AttackScopeState& state) const {
    ops_->end_attack_scope(match, state);
}

const TurnPolicy& sequential_policy() {
    static const TurnPolicy POLICY(SEQUENTIAL_OPS);
    return POLICY;
}

const TurnPolicy& simultaneous_policy() {
    static const TurnPolicy POLICY(SIMULTANEOUS_OPS);
    return POLICY;
}

const TurnPolicy& turn_policy(const MatchState& match) {
    return simultaneous_active(match) ? simultaneous_policy() : sequential_policy();
}

bool say_queued_reaction_worm(MatchDelivery& delivery, std::uint32_t team, std::uint32_t worm) {
    MatchState& match = delivery.context();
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
}

}  // namespace wh::sim
