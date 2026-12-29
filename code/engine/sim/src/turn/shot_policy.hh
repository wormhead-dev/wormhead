// SPDX-License-Identifier: GPL-3.0-or-later
// The part of the turn policy that keeps the books on shots: whether a team
// has a shot and its ammunition, whose shot a hit counts for, the shots'
// statistics, and the attack sources that shared weapon, object and
// projectile code opens around an attack.
#pragma once

#include <match/handlers.hh>

#include <wh/ids/weapon.hh>

#include <cstdint>

namespace wh::sim {

struct MineBlock;

class ShotPolicy {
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

    ShotPolicy() = default;
    ShotPolicy(const ShotPolicy&) = delete;
    ShotPolicy& operator=(const ShotPolicy&) = delete;
    ShotPolicy(ShotPolicy&&) = delete;
    ShotPolicy& operator=(ShotPolicy&&) = delete;
    virtual ~ShotPolicy() = default;

    // Shot availability and ammo.
    [[nodiscard]] virtual bool shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon,
                                              bool repeat_shot) const = 0;

    [[nodiscard]] bool shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon) const {
        return shot_available(match, team, weapon, false);
    }

    [[nodiscard]] virtual bool take_reserved_ammo(MatchState& match, std::uint32_t team) const = 0;
    [[nodiscard]] virtual bool rope_rethrow_starts_new_shot(const MatchState& match) const = 0;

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

}  // namespace wh::sim
