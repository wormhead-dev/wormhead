// SPDX-License-Identifier: GPL-3.0-or-later
// The hooks of WORMHEAD's simultaneous turn window in the manager's turn
// (wh/sim/state/simultaneous_turns.hh).
#pragma once

#include <match/handlers.hh>

#include <wh/ids/weapon.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <cstdint>

namespace wh::sim {

// Starts every other team in play beside the turn's holder: its next worm
// (message NEXT_WORM), its turn's start (TURN_STARTS) and its started notice
// (TURN_STARTED), as the holder's turn got them. Nothing outside a
// simultaneous window, while worms are being placed or after a fault.
void start_simultaneous_turns(Manager& manager, MatchDelivery& delivery);

// Ends every team still playing in the window, the holder first, and closes
// the window when none is left.
void end_simultaneous_turns(Manager& manager, MatchDelivery& delivery);

// Ends one team's turn in the window: its TURN_ENDS, WORM_TURN_OVER and
// RETREAT_ENDS, and closes the window when it was the last team playing.
void end_simultaneous_team(Manager& manager, MatchDelivery& delivery, std::uint32_t team);

// Sets whether `team` may choose its worm now: the holder's choice is WA's
// frame flag, another playing team's its bit in the side state.
void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed);

// Whether a finished simultaneous window has settled: the physics and the
// losing-control countdown are at rest, and no team has a weapon's effects
// still running (TeamBlock::busy, walking shots or detonators). True outside
// simultaneous play.
[[nodiscard]] bool simultaneous_settled(const MatchState& match);

// Reserves the ammo of `team`'s shot with `weapon` in a simultaneous window:
// true when the team already holds that shot's reservation, else when its
// alliance has ammo, takes one and records it; false when none is left. A
// repeated weapon's later shot (`repeat_shot`) needs an actual round left and
// leaves the taking to the team, which owes it.
[[nodiscard]] bool reserve_simultaneous_ammo(MatchState& match, std::uint32_t team, ids::Weapon weapon,
                                             bool repeat_shot = false);

// Whether `team`'s shot with `weapon` may still start in a simultaneous
// window: the team already reserved it, or its alliance has ammo left. A
// repeated weapon's later shot (`repeat_shot`) needs an actual round left.
// True outside simultaneous play.
[[nodiscard]] bool simultaneous_shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon,
                                               bool repeat_shot = false);

// Takes `team`'s recorded ammo reservation, if any: the ammo was already
// taken at the shot, so a later deduction is skipped. True when one was held.
[[nodiscard]] bool take_simultaneous_ammo(MatchState& match, std::uint32_t team);

// Adds a turn-ending shot by `team`'s `worm`: ready earlier shots are counted
// first, the new shot stays outstanding until its attack resolves, and the
// source becomes the oldest outstanding shot.
void add_simultaneous_team_shot(MatchState& match, std::uint32_t team, std::uint32_t worm);

// Begins resolving an attack message for `team`: selects an outstanding shot
// as the damage source and returns the shot's 1-based index (0 when there is
// none). With `worm` the shot is the earliest outstanding one by that worm;
// without it, the oldest outstanding shot.
[[nodiscard]] std::uint32_t begin_simultaneous_attack(MatchState& match, std::uint32_t team, std::uint32_t worm = 0);

// Adds `damage` and a kill to the selected source shot of `team`; true when
// the damage belonged to a shot record. Outside an attack message, a direct
// hit resolves that shot and advances to the next outstanding one.
[[nodiscard]] bool add_simultaneous_shot_damage(MatchState& match, std::uint32_t team, std::uint32_t shooter_worm,
                                                std::uint32_t damage, bool kill);

// Finishes the attack selected by begin_simultaneous_attack: resolves its
// shot and moves the source to a later outstanding shot when there is one.
// True when a later shot took over; false when the caller restores its
// previous source.
[[nodiscard]] bool finish_simultaneous_attack(MatchState& match, std::uint32_t team, std::uint32_t shot);

// Restores the window's damage source fields saved around an attack message.
void restore_simultaneous_source(MatchState& match, std::uint8_t team, std::uint8_t worm, std::uint32_t shot,
                                 std::uint32_t depth, bool environmental = false);

// Clears the window's damage source fields once its turns have ended, so
// damage sent between windows is not credited to the window's last shooter.
void clear_simultaneous_source(MatchState& match);

// Records which shooter (or environmental blast) the attack being sent
// belongs to, until the guard goes out of scope. Outside an active
// simultaneous window it does nothing. `source_team` with `worm` overrides an
// environmental blast's attribution; `preserve` keeps the enclosing source.
class SimultaneousAttackBinding {
public:
    SimultaneousAttackBinding(MatchState& match, std::uint32_t worm, bool environmental = false,
                              std::int32_t source_team = 0, bool preserve = false);
    ~SimultaneousAttackBinding();

    SimultaneousAttackBinding(const SimultaneousAttackBinding&) = delete;
    SimultaneousAttackBinding& operator=(const SimultaneousAttackBinding&) = delete;

private:
    MatchState& match_;
    bool active_ = false;
    std::uint8_t previous_worm_ = 0;
    std::uint8_t previous_team_ = 0;
    std::uint8_t previous_environmental_ = 0;
};

// The damage-source scope of an attack message: selects its shot (by the
// binding's worm when there is one), and on exit advances or restores the
// enclosing source. Outside an active simultaneous window it does nothing.
class SimultaneousAttackScope {
public:
    SimultaneousAttackScope(MatchState& match, std::int32_t team);
    ~SimultaneousAttackScope();

    SimultaneousAttackScope(const SimultaneousAttackScope&) = delete;
    SimultaneousAttackScope& operator=(const SimultaneousAttackScope&) = delete;

private:
    MatchState& match_;
    bool active_ = false;
    std::uint8_t previous_team_ = 0;
    std::uint8_t previous_worm_ = 0;
    std::uint32_t previous_shot_ = 0;
    std::uint32_t previous_depth_ = 0;
    std::uint8_t previous_environmental_ = 0;
    std::uint8_t selected_team_ = 0;
    std::uint32_t selected_shot_ = 0;
};

// Counts `team`'s resolved or damaged shots into their shooters' statistics
// and clears the ready marks. Doing nothing outside active simultaneous side
// state or for a team past the six.
void finish_simultaneous_team_shot(MatchState& match, std::uint32_t team);

// Counts each playing team's outstanding shots in the window into its worms'
// shot statistics once the window's damage has settled, unresolved shots
// being misses, and clears the marks.
void finish_simultaneous_shot_stats(MatchState& match);

// Whether `team`'s action `id` is refused in a simultaneous window: while its
// retreat runs weapon actions are refused and movement is let through; once
// the window's time expired, only finishing a running action or moving in a
// legitimate retreat is let through.
[[nodiscard]] bool simultaneous_blocks_action(MatchState& match, std::uint32_t team, MessageId id);

}  // namespace wh::sim
