// SPDX-License-Identifier: GPL-3.0-or-later
// The match-wide state WA.exe keeps in the match's data and writes at the head of the
// sync stream, region by region. Each region is a struct with WA.exe's layout,
// so it is its own stream image (stream_block.hh). Fields are named after what
// the code that uses them does with them; a field whose use is not known yet
// is unknown_<n>, and still travels through the stream byte for byte.
#pragma once

#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/worm_state.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

// The frame counter and the clocks (0x38 bytes).
struct FrameBlock {
    std::int32_t unknown_1;      // 2048, or 1792 below logic version -1, set at match setup
    std::uint32_t frame;             // the frame counter: +1 at the end of every step
    std::uint32_t stepping;          // 1 from the turn control's message PRE_PHYSICS to the end of the step
    std::uint32_t match_time_ms;     // +20 per frame
    std::uint32_t turn_time_ms;      // +20 per frame
    std::int32_t physics_countdown;  // frames of physics still to run; may go negative
    std::int32_t water_level;        // the water's surface, in pixels
    std::int32_t lowest_spawn_y;     // the lowest y a worm may be placed at
    std::int32_t water_level_copy;   // a second copy of water_level
    std::uint32_t worm_select;  // the turn's worm may still be chosen (messages KEY_PRESSED, WEAPON_USED, TIMEOUT)
    std::uint32_t movement_speed;    // what damage is multiplied by: 1, or 2 under Damage x2
    std::int32_t gravity_percent;    // 100, or 50 for a team with low gravity
    std::int32_t most_team_health;   // the highest team health total, the health bars' full width
    std::uint32_t turn_team;         // the team whose turn it is, 0 once it has ended
};

static_assert(sizeof(FrameBlock) == 0x38);

// The entity-handle registry. Mines and some other entities
// take a handle from it; slots are reused through a stack.
inline constexpr std::size_t HANDLE_SLOTS = 1024;

struct HandleRegistry {
    std::array<std::uint32_t, HANDLE_SLOTS> free_slots;      // a stack of free slots
    std::array<std::uint32_t, HANDLE_SLOTS> slot_to_handle;
    std::array<std::uint32_t, HANDLE_SLOTS> handle_to_slot;
    std::uint32_t free_slot_count;
    std::uint32_t next_handle;
    // How many slots are in use and written to the stream: 1024 from
    // logic version 60, 256 before. Set at match setup, not written itself.
    std::uint32_t capacity;
};

static_assert(sizeof(HandleRegistry) == 0x300C);

// A Fisher-Yates shuffle bag (0x194 bytes); the drawers use them in adjacent
// pairs.
struct ShuffleBag {
    std::array<std::uint32_t, 100> entries;
    std::int32_t remaining;
};

static_assert(sizeof(ShuffleBag) == 0x194);

// The game state: PLAYING while the round goes on, and any other value ends
// it. A mission's crate gone, or the turn's end when the round ends with
// it, makes it OVER; an error the match shows a message for, FAULT; an
// online recording played without a display, once nothing moves,
// PLAYBACK_SETTLED.
enum class GameState : std::uint32_t {
    PLAYING = 0,
    OVER = 4,
    FAULT = 6,
    PLAYBACK_SETTLED = 8,
};

// The crate and weapon bags, the wind and the two random generators the
// checksum covers (0x101C bytes).
struct RandomBlock {
    std::array<ShuffleBag, 10> bags;
    std::int32_t excluded_drop_kind_shift;  // moves the weapon-drop picker's excluded kind from 25 to 24
    std::int32_t score_spending_blocked;  // the worm's score event runs only while 0
    std::int32_t particle_event_variant;  // picks event 118 (0) or 119 for worm particles
    std::int32_t quake_shake;  // 8 * the earthquake's strength; resting things shake by it
    std::int32_t
        active_team;  // set by manager message EARTHQUAKE; resting entities' earthquake shake is judged from it
    std::uint32_t event_this_turn;  // cleared at the start of each turn
    std::uint32_t match_random;  // the match's random step's state
    std::uint32_t secondary_random;  // the plain generator effects draw from
    std::array<std::int32_t, 6> health_bar_shown;  // 16.16 of the panel's width, per team
    std::array<std::int32_t, 6> health_bar_target;
    GameState game_state;
};

static_assert(sizeof(RandomBlock) == 0x101C);
static_assert(offsetof(RandomBlock, match_random) == 0xFE0);

// One worm's record in its team (the worm control, 0x9C bytes).
struct WormRecord {
    WormState control_state;  // the worm's state as the turn logic sees it
    std::int32_t teleports;  // times it teleported (state TELEPORTING)
    std::int32_t turn_seconds;  // whole seconds of its turns, added when a turn ends
    std::int32_t alive_until_second;  // the turn clock's second, refreshed while it lives
    std::int32_t most_kills_in_a_turn;
    std::int32_t most_damage_in_a_turn;
    std::int32_t pickups_kind_1;
    std::int32_t pickups_kind_4;
    std::int32_t pickups_kind_2;
    std::int32_t pickups_kind_5;
    std::int32_t highest_flight;  // the most the worm went above the map's top
    std::int32_t widest_flight;  // the most it went past the map's sides
    std::uint32_t home_runs;  // worms it batted off the map (message HOME_RUN)
    std::uint32_t turns_played;  // turns in which it pressed a key
    std::array<std::uint32_t, 5> use_counts;
    std::uint32_t shots_fired;
    std::uint32_t shots_missed;
    std::uint32_t pending_damage;  // health lost this turn, shown and cleared at its end (message SHOW_DAMAGE)
    std::uint32_t starting_health;
    std::int32_t health;  // compared signed; 0 or less once the worm is dead
    std::uint32_t kills;
    std::uint32_t damage_to_enemies;
    std::uint32_t allies_killed;
    std::uint32_t damage_to_allies;
    std::uint32_t damage_received;  // from the turns that knocked it out
    std::uint32_t queued_reactions;
    std::array<std::uint8_t, 0x14> name;  // the worm's name, also its reaction buffer
    std::uint32_t kept_weapon;  // the weapon it keeps for its next turn
    std::uint32_t killer_team;
    std::uint32_t killer_slot;
    std::uint32_t turn_running;  // nonzero while the worm's turn is still running
};

static_assert(sizeof(WormRecord) == 0x9C);

// One team's record (0x51C bytes).
struct TeamRecord {
    // The PREVIOUS team's alliance group: the roster builder writes
    // team k's group into record k + 1, and every reader indexes the records
    // from 1, so the two cancel out. The first record's, which no team owns,
    // counts the turn's damage.
    std::int32_t previous_alliance_group;
    std::array<std::uint8_t, 0x10> name;
    std::uint32_t unknown_1;
    std::int32_t total_health;  // the starting health of all its worms
    std::array<WormRecord, 8> worms;
    std::int32_t hud_figure;  // the value the manager's animated HUD figure shows for it
    std::uint32_t roster_byte_2;  // the scheme roster record's byte +2
    std::uint32_t unknown_2;  // zeroed at roster build
    std::uint32_t eliminated;
    std::int32_t player;  // the owning player, negative for none
    std::uint32_t active_worm;  // 1-based, 0 for none
    std::int32_t worm_count;
    std::uint32_t flags;  // manager messages WEAPON_USED and UTILITY_EFFECT clear and set bits
};

static_assert(sizeof(TeamRecord) == 0x51C);

// One alliance's inventory (0x238 bytes), indexed by alliance group.
struct AllianceInventory {
    std::array<std::int32_t, 71> counts;  // weapon counts; 67..70 are the retreat and sudden-death amounts
    std::array<std::int32_t, 71> flags;  // weapon enables
};

static_assert(sizeof(AllianceInventory) == 0x238);

// The teams and their worms (0x2C10 bytes).
struct TeamRegion {
    // The turn's kills; with the turn's damage (the first team record's
    // previous_alliance_group) they decide the instant replay.
    std::uint32_t turn_kills;
    std::array<TeamRecord, 6> teams;
    std::int32_t last_team_alliance_group;  // the sixth team's shifted alliance slot
    std::uint32_t team_count;
    std::array<AllianceInventory, 6> inventories;
    std::uint32_t alliance_group_count;
    std::uint32_t unknown_1;
    std::uint32_t worm_awaiting_spawn;  // cleared when the turn scheduler re-seeds
};

static_assert(sizeof(TeamRegion) == 0x2C10);

// Everything the match's data holds that the stream carries.
struct MatchData {
    FrameBlock frame;
    HandleRegistry handles;
    RandomBlock random;
    TeamRegion teams;
    // Per alliance, the turns its teams have started; the weapons'
    // delays count down once it passes 1. Written after the team region
    // from logic version 301 when SettingsBlock::weapon_drop_flags_hidden is
    // clear.
    std::array<std::int32_t, 6> alliance_turns;
};

}  // namespace wh::sim
