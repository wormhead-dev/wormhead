// SPDX-License-Identifier: GPL-3.0-or-later
// The root of the match's object tree: the game manager's stream state, its
// two blocks. The second holds the turn: who
// plays, the turn and retreat timers, the turn scheduler, the kill and
// damage bookkeeping.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

// Written after class tag 5: the frame's events. Each event is a
// 16.16 progress through it (negative when none runs) and its length in
// seconds; the eased values follow it.
struct ManagerFrameBlock {
    std::uint32_t in_step;                // 1 from message PRE_PHYSICS to the end of message FRAME
    std::uint32_t crowd_called;           // set by message ROUND_OVER
    // The water's rise (message WATER_RISE): from and to (16.16 heights),
    // the progress and the rise's length.
    std::int32_t water_rise_from;
    std::int32_t water_rise_to;
    std::int32_t water_rise_progress;
    std::int32_t water_rise_seconds;
    // A flash of the sky (message FLASH): its strength, eased toward
    // its target, the progress and the length.
    std::int32_t flash;
    std::int32_t flash_target;
    std::int32_t flash_progress;
    std::int32_t flash_seconds;
    // An earthquake (message EARTHQUAKE): its strength, eased toward its
    // target, the progress and the length. Its strength times 8 shakes
    // resting entities.
    math::Fixed quake;
    math::Fixed quake_target;
    std::int32_t quake_progress;
    std::int32_t quake_seconds;
    std::int32_t panel_shown;             // the team panel's slide, eased toward panel_target
    std::int32_t panel_target;
    std::int32_t panel_hide_delay;        // 50 frames after a key, the panel slides away
    std::int32_t team_count;
    // A rain of projectiles (message RAIN): the team that sent
    // it, the projectiles left, the time to the next, the interval, the
    // weapon.
    std::int32_t rain_parameter;
    std::int32_t rain_left;
    std::int32_t rain_timer_ms;
    std::int32_t rain_interval_ms;
    ids::Weapon rain_weapon;
    std::uint32_t board_long_hold;        // the message board shows a line held three times as long
};

static_assert(sizeof(ManagerFrameBlock) == 0x60);
static_assert(offsetof(ManagerFrameBlock, quake) == 0x28);
static_assert(offsetof(ManagerFrameBlock, team_count) == 0x44);
static_assert(StreamBlock<ManagerFrameBlock>);

// The round-robin turn scheduler's cursors.
struct TurnCursors {
    std::uint32_t alliance;               // the alliance whose turn was last
    std::array<std::uint32_t, 6> teams;   // per alliance, its next team to try
    // Set while the worms are being placed: the round's time and the turn
    // count stand still. Once no worm waits to be placed, the scheduler
    // seeds its cursors again and clears it.
    std::uint32_t placing_worms;
};

static_assert(sizeof(TurnCursors) == 0x20);

// Written after class tag 6.
struct ManagerTurnBlock {
    // The weapon drops after a turn: how many have fallen, how
    // many from the rich list, and the frame of the last of those.
    std::int32_t drops;
    std::int32_t rich_drops;
    std::uint32_t rich_drop_frame;
    std::uint32_t scheduler_team_count;
    TurnCursors cursors;
    TurnCursors saved_cursors;                    // the scheduler's state while it peeks
    std::uint32_t team;                           // the team whose turn it is, 1-based, 0 between turns
    std::uint32_t worm;                           // its worm, 1-based
    // The team and worm of the turn being played or just
    // played, until its end has been reacted to.
    std::uint32_t last_team;
    std::uint32_t last_worm;
    std::uint32_t speech_team;                    // the team the turn's end speaks for
    std::uint32_t match_start_pending;            // 1 until the first turn's start is announced
    std::uint32_t round_over;                     // the round is over and its end announced
    // The round's end announces the teams left one by one; the next
    // team to look at, from 1 (0 before the round has ended).
    std::uint32_t standing_cursor;
    std::uint32_t turn_end_phase;
    std::uint32_t worm_turn_ended;
    std::uint32_t sudden_death_turns;             // turns left until sudden death
    std::uint32_t sudden_death;                   // sudden death has begun
    std::uint32_t water_rise_pending;             // the water rises at the turn's end
    std::uint32_t poison_pending;                 // the turn's end hurts poisoned worms (message POISON)
    std::uint32_t timer_frozen;                   // set by message WAIT, cleared by TEAM_READY
    std::uint32_t shot_ended_turn;                // the turn's shot ended it
    std::uint32_t timer_warning_played;
    std::uint32_t retreat_expired;
    std::uint32_t retreat_active;
    std::uint32_t retreat_time_ms;                // counts down by 20 a frame
    std::uint32_t retreat_time_total_ms;
    std::uint32_t last_timer_second;
    std::uint32_t round_time_left_ms;             // sudden death follows when it runs out
    std::uint32_t smoothed_turn_time_ms;
    std::int32_t turn_time_left_ms;               // counts down by 20 a frame
    std::uint32_t timer_shown;                    // eased toward timer_target by 3276 a frame
    std::uint32_t timer_target;
    std::uint32_t timer_urgency;                  // grows faster in the last five seconds
    std::uint32_t drop_pending;                   // a weapon may drop at the next turn's end
    std::uint32_t drop_falling;                   // a dropped crate still moves
    std::uint32_t kills;
    std::uint32_t damage_dealt;
    std::uint32_t fired;                          // the turn's worm fired
    std::array<std::uint32_t, 4> status_teams;    // per status band (message EXPLOSION_HIT), the last team
    std::uint32_t killed_by_team;                 // a team that took revenge this turn
    std::uint32_t ally_kill_team;
    std::uint32_t self_kill_team;
    std::uint32_t worm_died;                      // set by message WORM_DIED while a team is shown
    std::uint32_t reacted;                        // the turn's end has been reacted to
    std::uint32_t highest_damage;
    std::uint32_t highest_damage_team;
    std::int32_t crate_shower_timer_ms;           // 4000 again after each drop attempt
    std::uint32_t crate_shower_left;
    std::uint32_t turn_time_doublings;            // message UTILITY_EFFECT's 'E' count, capped by the scheme
    std::uint32_t crate_shower_started;
    math::Fixed active_worm_x;
    math::Fixed active_worm_y;
    std::uint32_t drop_announced;                 // a weapon drop wants message ANNOUNCE
    std::int32_t turn_number;                     // the scheme event queue's clock
    std::int32_t event_queue_index;
    std::int32_t setup_queue_index;
    std::uint32_t setup_queue_blocked;
    std::uint32_t setup_queue_call_pending;
    std::int32_t animated_value;                  // the HUD's animated team figure, only ever rising
    std::int32_t animated_value_target;
};

static_assert(sizeof(ManagerTurnBlock) == 0x138);
static_assert(offsetof(ManagerTurnBlock, team) == 0x50);
static_assert(offsetof(ManagerTurnBlock, turn_time_left_ms) == 0xB0);
static_assert(offsetof(ManagerTurnBlock, killed_by_team) == 0xE4);
static_assert(offsetof(ManagerTurnBlock, active_worm_x) == 0x110);
static_assert(StreamBlock<ManagerTurnBlock>);

// The root: the game manager (stream tags 5 and 6, registry key (0, 20)).
struct Manager {
    static constexpr KindTag KIND_TAG = KindTag::MANAGER;
    StreamKeys keys{.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::MANAGER)};
    ManagerFrameBlock frame;
    ManagerTurnBlock turn;
};

}  // namespace wh::sim
