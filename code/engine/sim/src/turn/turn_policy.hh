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

    struct Ops {
        std::uint32_t (*state_checksum)(const MatchState& match);
        bool (*timer_runs)(MatchState& match, const ManagerTurnBlock& turn);
        void (*start_turn_extension)(Manager& manager, MatchDelivery& delivery);
        void (*end_turn)(Manager& manager, MatchDelivery& delivery);
        void (*advance_turn)(Manager& manager, MatchDelivery& delivery);
        bool (*window_settled)(const MatchState& match);
        bool (*may_choose_worm)(const MatchState& match, std::uint32_t team);
        void (*set_worm_choice)(MatchState& match, std::uint32_t team, bool allowed);
        void (*clear_worm_choice_on_key)(MatchState& match, std::uint32_t team);
        bool (*blocks_action)(MatchState& match, std::uint32_t team, MessageId id);
        bool (*blocks_weapon_select)(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team);
        void (*weapon_used)(Manager& manager, const Message& message, MatchDelivery& delivery);
        void (*weapon_done)(Manager& manager, const Message& message, MatchDelivery& delivery);
        void (*end_turn_message)(Manager& manager, const Message& message, MatchDelivery& delivery);
        bool (*surrender_has_turn)(const MatchState& match, const ManagerTurnBlock& turn, std::int32_t team);
        void (*finish_surrender)(Manager& manager, MatchDelivery& delivery, std::int32_t team);
        void (*next_worm)(Manager& manager, const Message& message, MatchDelivery& delivery);
        bool (*shot_available)(const MatchState& match, std::uint32_t team, ids::Weapon weapon, bool repeat_shot);
        bool (*take_reserved_ammo)(MatchState& match, std::uint32_t team);
        bool (*rope_rethrow_starts_new_shot)(const MatchState& match);
        std::uint32_t& (*retreat_time_ms)(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team);
        void (*crate_shower_started)(MatchState& match, std::uint32_t team);
        void (*resolve_damage_source)(const MatchState& match, const ManagerTurnBlock& turn, std::int32_t& shooter_team,
                                      std::int32_t& shooter_worm, bool& environmental);
        void (*record_shot_damage)(MatchState& match, const ManagerTurnBlock& turn, std::uint32_t shooter_team,
                                   std::uint32_t shooter_worm, std::uint32_t damage, bool kill, bool environmental);
        void (*finish_shot_stats)(MatchState& match);
        bool (*self_kill_shot_ended)(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team);
        bool (*say_queued_reaction)(Manager& manager, MatchDelivery& delivery);
        void (*clear_damage_source)(MatchState& match);
        bool (*opens_strike_scope)(const MatchState& match);
        std::uint32_t (*mine_shot_worm)(const MatchState& match, const MineBlock& mine);
        void (*begin_attack_binding)(MatchState& match, AttackBindingState& state, std::uint32_t worm,
                                     bool environmental, std::int32_t source_team, bool preserve);
        void (*end_attack_binding)(MatchState& match, const AttackBindingState& state);
        void (*begin_attack_scope)(MatchState& match, AttackScopeState& state, std::int32_t team);
        void (*end_attack_scope)(MatchState& match, AttackScopeState& state);
    };

    TurnPolicy(const TurnPolicy&) = delete;
    TurnPolicy& operator=(const TurnPolicy&) = delete;

    // The side state's part of the match checksum (0 when there is none).
    [[nodiscard]] std::uint32_t state_checksum(const MatchState& match) const;

    // The turn's clock, lifecycle and frame.
    [[nodiscard]] bool timer_runs(MatchState& match, const ManagerTurnBlock& turn) const;
    void start_turn_extension(Manager& manager, MatchDelivery& delivery) const;
    void end_turn(Manager& manager, MatchDelivery& delivery) const;
    void advance_turn(Manager& manager, MatchDelivery& delivery) const;
    [[nodiscard]] bool window_settled(const MatchState& match) const;

    // Worm choice, actions and the manager's messages.
    [[nodiscard]] bool may_choose_worm(const MatchState& match, std::uint32_t team) const;
    void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) const;
    void clear_worm_choice_on_key(MatchState& match, std::uint32_t team) const;
    [[nodiscard]] bool blocks_action(MatchState& match, std::uint32_t team, MessageId id) const;
    [[nodiscard]] bool blocks_weapon_select(const MatchState& match, const ManagerTurnBlock& turn,
                                            std::uint32_t team) const;
    void weapon_used(Manager& manager, const Message& message, MatchDelivery& delivery) const;
    void weapon_done(Manager& manager, const Message& message, MatchDelivery& delivery) const;
    void end_turn_message(Manager& manager, const Message& message, MatchDelivery& delivery) const;
    [[nodiscard]] bool surrender_has_turn(const MatchState& match, const ManagerTurnBlock& turn,
                                          std::int32_t team) const;
    void finish_surrender(Manager& manager, MatchDelivery& delivery, std::int32_t team) const;
    void next_worm(Manager& manager, const Message& message, MatchDelivery& delivery) const;

    // Shot availability and ammo.
    [[nodiscard]] bool shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon,
                                      bool repeat_shot = false) const;
    [[nodiscard]] bool take_reserved_ammo(MatchState& match, std::uint32_t team) const;
    [[nodiscard]] bool rope_rethrow_starts_new_shot(const MatchState& match) const;
    [[nodiscard]] std::uint32_t& retreat_time_ms(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team) const;
    void crate_shower_started(MatchState& match, std::uint32_t team) const;

    // Damage attribution, shot statistics and reactions.
    void resolve_damage_source(const MatchState& match, const ManagerTurnBlock& turn, std::int32_t& shooter_team,
                               std::int32_t& shooter_worm, bool& environmental) const;
    void record_shot_damage(MatchState& match, const ManagerTurnBlock& turn, std::uint32_t shooter_team,
                            std::uint32_t shooter_worm, std::uint32_t damage, bool kill, bool environmental) const;
    void finish_shot_stats(MatchState& match) const;
    [[nodiscard]] bool self_kill_shot_ended(const MatchState& match, const ManagerTurnBlock& turn,
                                            std::uint32_t team) const;
    [[nodiscard]] bool say_queued_reaction(Manager& manager, MatchDelivery& delivery) const;
    void clear_damage_source(MatchState& match) const;
    [[nodiscard]] bool opens_strike_scope(const MatchState& match) const;
    [[nodiscard]] std::uint32_t mine_shot_worm(const MatchState& match, const MineBlock& mine) const;

    // Attack source scopes used by shared weapon, object and projectile code.
    void begin_attack_binding(MatchState& match, AttackBindingState& state, std::uint32_t worm, bool environmental,
                              std::int32_t source_team, bool preserve) const;
    void end_attack_binding(MatchState& match, const AttackBindingState& state) const;
    void begin_attack_scope(MatchState& match, AttackScopeState& state, std::int32_t team) const;
    void end_attack_scope(MatchState& match, AttackScopeState& state) const;

private:
    explicit TurnPolicy(const Ops& ops);
    const Ops* ops_ = nullptr;
    friend const TurnPolicy& sequential_policy();
    friend const TurnPolicy& simultaneous_policy();
};

// The policy `match`'s active rules select: simultaneous only under the
// WORMHEAD active-rules turn mode and SETTLE policy, otherwise sequential.
[[nodiscard]] const TurnPolicy& turn_policy(const MatchState& match);

[[nodiscard]] const TurnPolicy& sequential_policy();
[[nodiscard]] const TurnPolicy& simultaneous_policy();

// One worm's queued reaction line, shared by both policies' turn speech.
[[nodiscard]] bool say_queued_reaction_worm(MatchDelivery& delivery, std::uint32_t team, std::uint32_t worm);

}  // namespace wh::sim
