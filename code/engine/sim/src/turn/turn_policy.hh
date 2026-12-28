// SPDX-License-Identifier: GPL-3.0-or-later
// The turn-mode policy: WA's sequential turns and WORMHEAD's simultaneous
// turns as one interface, chosen from the match's active rules. Shared
// manager, weapon and worm code names the operation it needs, and the
// sequential and simultaneous implementations hold the mode's behavior.
#pragma once

#include <match/handlers.hh>

#include <wh/ids/weapon.hh>

#include <cstdint>

namespace wh::sim {

struct MineBlock;

class TurnPolicy {
public:
    struct AttackBindingState {
        bool active = false;
        std::uint8_t previous_worm = 0;
        std::uint8_t previous_team = 0;
        std::uint8_t previous_environmental = 0;
    };

    struct AttackScopeState {
        bool active = false;
        std::uint8_t previous_team = 0;
        std::uint8_t previous_worm = 0;
        std::uint8_t previous_environmental = 0;
        std::uint32_t previous_shot = 0;
        std::uint32_t previous_depth = 0;
        std::uint8_t selected_team = 0;
        std::uint32_t selected_shot = 0;
    };

    TurnPolicy() = default;
    TurnPolicy(const TurnPolicy&) = delete;
    TurnPolicy& operator=(const TurnPolicy&) = delete;
    TurnPolicy(TurnPolicy&&) = delete;
    TurnPolicy& operator=(TurnPolicy&&) = delete;
    virtual ~TurnPolicy();

    // The side state's part of the match checksum (0 when there is none).
    [[nodiscard]] virtual std::uint32_t state_checksum(const MatchState& match) const = 0;

    // The turn's clock, lifecycle and frame.
    [[nodiscard]] virtual bool timer_runs(MatchState& match, const ManagerTurnBlock& turn) const = 0;
    // One frame off the turn's time.
    virtual void count_turn_time(ManagerTurnBlock& turn, MatchDelivery& delivery) const = 0;
    // `team`'s hot seat delay begins or is over.
    virtual void hold_turn_time(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team, bool held) const = 0;
    // `team`'s turn time and the doublings it has had.
    [[nodiscard]] virtual std::int32_t& turn_time_left_ms(MatchState& match, ManagerTurnBlock& turn,
                                                          std::uint32_t team) const = 0;
    [[nodiscard]] virtual std::uint32_t& turn_time_doublings(MatchState& match, ManagerTurnBlock& turn,
                                                             std::uint32_t team) const = 0;
    // The team a message from a team or from its worm counts for: the turn's
    // shown team or, when every team keeps its own clock, the sender's.
    [[nodiscard]] virtual std::uint32_t message_team(const MatchState& match, const ManagerTurnBlock& turn,
                                                     const Message& message) const = 0;
    virtual void start_turn_extension(Manager& manager, MatchDelivery& delivery) const = 0;
    virtual void end_turn(Manager& manager, MatchDelivery& delivery) const = 0;
    virtual void advance_turn(Manager& manager, MatchDelivery& delivery) const = 0;
    [[nodiscard]] virtual bool window_settled(const MatchState& match) const = 0;

    // Worm choice, actions and the manager's messages.
    [[nodiscard]] virtual bool may_choose_worm(const MatchState& match, std::uint32_t team) const = 0;
    virtual void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) const = 0;
    virtual void clear_worm_choice_on_key(MatchState& match, std::uint32_t team) const = 0;
    [[nodiscard]] virtual bool blocks_action(MatchState& match, std::uint32_t team, MessageId id) const = 0;
    [[nodiscard]] virtual bool blocks_weapon_select(const MatchState& match, const ManagerTurnBlock& turn,
                                                    std::uint32_t team) const = 0;
    virtual void weapon_used(Manager& manager, const Message& message, MatchDelivery& delivery) const = 0;
    virtual void weapon_done(Manager& manager, const Message& message, MatchDelivery& delivery) const = 0;
    virtual void end_turn_message(Manager& manager, const Message& message, MatchDelivery& delivery) const = 0;
    [[nodiscard]] virtual bool surrender_has_turn(const MatchState& match, const ManagerTurnBlock& turn,
                                                  std::int32_t team) const = 0;
    virtual void finish_surrender(Manager& manager, MatchDelivery& delivery, std::int32_t team) const = 0;
    virtual void next_worm(Manager& manager, const Message& message, MatchDelivery& delivery) const = 0;

    // Shot availability and ammo.
    [[nodiscard]] virtual bool shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon,
                                              bool repeat_shot) const = 0;

    [[nodiscard]] bool shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon) const {
        return shot_available(match, team, weapon, false);
    }

    [[nodiscard]] virtual bool take_reserved_ammo(MatchState& match, std::uint32_t team) const = 0;
    [[nodiscard]] virtual bool rope_rethrow_starts_new_shot(const MatchState& match) const = 0;
    [[nodiscard]] virtual std::uint32_t& retreat_time_ms(MatchState& match, ManagerTurnBlock& turn,
                                                         std::uint32_t team) const = 0;
    // Whether `team`'s retreat runs: the turn's, or the team's own where
    // every team keeps its own.
    [[nodiscard]] virtual bool retreat_runs(const MatchState& match, const ManagerTurnBlock& turn,
                                            std::uint32_t team) const = 0;
    virtual void crate_shower_started(MatchState& match, std::uint32_t team) const = 0;

    // Damage attribution, shot statistics and reactions.
    virtual void resolve_damage_source(const MatchState& match, const ManagerTurnBlock& turn,
                                       std::int32_t& shooter_team, std::int32_t& shooter_worm,
                                       bool& environmental) const = 0;
    virtual void record_shot_damage(MatchState& match, const ManagerTurnBlock& turn, std::uint32_t shooter_team,
                                    std::uint32_t shooter_worm, std::uint32_t damage, bool kill,
                                    bool environmental) const = 0;
    virtual void finish_shot_stats(MatchState& match) const = 0;
    [[nodiscard]] virtual bool self_kill_shot_ended(const MatchState& match, const ManagerTurnBlock& turn,
                                                    std::uint32_t team) const = 0;
    [[nodiscard]] virtual bool say_queued_reaction(Manager& manager, MatchDelivery& delivery) const = 0;
    virtual void clear_damage_source(MatchState& match) const = 0;
    [[nodiscard]] virtual bool opens_strike_scope(const MatchState& match) const = 0;
    [[nodiscard]] virtual std::uint32_t mine_shot_worm(const MatchState& match, const MineBlock& mine) const = 0;

    // Attack source scopes used by shared weapon, object and projectile code.
    virtual void begin_attack_binding(MatchState& match, AttackBindingState& state, std::uint32_t worm,
                                      bool environmental, std::int32_t source_team, bool preserve) const = 0;
    virtual void end_attack_binding(MatchState& match, const AttackBindingState& state) const = 0;
    virtual void begin_attack_scope(MatchState& match, AttackScopeState& state, std::int32_t team) const = 0;
    virtual void end_attack_scope(MatchState& match, AttackScopeState& state) const = 0;
};

// The policy `match`'s active rules select: simultaneous under WORMHEAD's
// active-rules SIMULTANEOUS turn mode (for either SETTLE or IMMEDIATE turn
// end), otherwise sequential.
[[nodiscard]] const TurnPolicy& turn_policy(const MatchState& match);

[[nodiscard]] const TurnPolicy& sequential_policy();
[[nodiscard]] const TurnPolicy& simultaneous_policy();

// One worm's queued reaction line, shared by both policies' turn speech.
[[nodiscard]] bool say_queued_reaction_worm(MatchDelivery& delivery, std::uint32_t team, std::uint32_t worm);

}  // namespace wh::sim
