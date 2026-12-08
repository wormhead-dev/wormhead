// SPDX-License-Identifier: GPL-3.0-or-later
// A team object's stream state.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <array>
#include <cstdint>

namespace wh::sim {

// Written after class tag 10.
struct TeamBlock {
    std::int32_t team;             // 1-based
    std::int32_t has_turn;         // set while the team has its turn
    std::int32_t player;           // the owning player; negative for none
    std::int32_t worm_done;        // the turn's worm is done (message WORM_DONE, cleared by WORM_FREE)
    std::int32_t worm;             // the worm whose turn it is, 1-based
    std::int32_t ammo_owed;        // the weapon in hand was used; one is taken when the turn ends
    std::int32_t speech_bank;      // the roster record's byte +1
    std::int32_t computer_turn;     // set for a computer team's turn
    std::int32_t reselect_blocked; // while set, no pending reselect applies
    std::int32_t turns_taken;
    ids::Weapon weapon;           // the weapon in hand
    ids::Weapon reselect_weapon;  // a weapon to select once the worm is free
    std::int32_t crate_pinged;     // message CRATE_PINGED's sound played; cleared by a weapon choice
    std::int32_t busy;  // effects of its weapon still running (messages PROJECTILE_LAUNCHED, PROJECTILE_GONE)
    std::int32_t walking_shots;  // messages FLIGHT_STARTED and FLIGHT_ENDED count it up and down
    std::int32_t detonators_out;  // messages DETONATOR_ARMED and DETONATOR_GONE count it up and down
    std::int32_t ready_countdown_ms;  // the wait message WAIT starts; message FRAME counts it down
    std::int32_t previous_ready_countdown_ms;  // for the last seconds' beeps
    std::int32_t weapon_choice_open;  // set at the turn's start and by 69, cleared by 70
    std::int32_t computer_level;
    std::array<std::int32_t, 100> worm_bag;  // the order the team's worms take turns in
    std::int32_t worm_bag_count;
    std::array<std::int32_t, 100> used_worm_bag;
    std::int32_t used_worm_bag_count;
};

static_assert(sizeof(TeamBlock) == 0x378);
static_assert(StreamBlock<TeamBlock>);

// The weapon in hand's traits, as the game reads them from its definition
// when it is chosen: how it is aimed, and the settings its status line shows.
struct WeaponTraits {
    std::int32_t shows_fuse = 0;
    std::int32_t shows_bounce = 0;
    std::int32_t aims_at_point = 0;
    std::int32_t aims_with_direction = 0;
    std::int32_t charges_power = 0;  // its launch has no fixed power, so its shot is charged
    std::int32_t aims_at_target = 0;
    std::int32_t uses_cursor = 0;
    std::int32_t detonates = 0;

    friend bool operator==(const WeaponTraits&, const WeaponTraits&) = default;
};

// A team's fields past its stream block that change how the match plays. The
// reload builds them afresh; the comparisons with WA.exe read them apart
// from the stream.
struct TeamTransient {
    WeaponTraits weapon_traits;
    std::int32_t stopped_shots = 0;  // messages SHOT_STOPPED and STOPPED_SHOT_GONE count it up and down
    ids::Weapon aim_weapon = ids::Weapon::NONE;  // the weapon of the aim message (WEAPON_SCAN)
    // Message AIM_POSITION placed the cursor; the next frame the camera looks
    // at the cursor (MatchTransient::cursor), and it is cleared.
    std::int32_t aim_shown = 0;

    friend bool operator==(const TeamTransient&, const TeamTransient&) = default;
};

// The six dwords a team writes to the unhashed record, in the order of the
// fields below.
struct TeamUnhashed {
    std::int32_t cursor_way;  // the cursor arrow's way, 1 or -1 (message SET_CURSOR_WAY)
    std::int32_t target_handle;  // the cursor's target picture (message SET_TARGET_HANDLE; the girders' handles)
    std::int32_t mark_x;  // where a target without a direction marked the cursor (message SET_TARGET)
    std::int32_t mark_y;
    std::int32_t marked;  // the mark shows
    std::int32_t mark_kept;  // the fire key came while marked; the next weapon keeps the mark
};

// A team (tag 10, registry key (team, 21)); its children are its worms, then
// its gravestones.
struct Team {
    static constexpr KindTag KIND_TAG = KindTag::TEAM;
    StreamKeys keys;
    TeamBlock block{};
    TeamUnhashed unhashed{};
    TeamTransient transient;
};

}  // namespace wh::sim
