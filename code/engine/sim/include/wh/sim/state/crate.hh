// SPDX-License-Identifier: GPL-3.0-or-later
// A crate's stream state: the entity base and the 0x3AC bytes after its
// tag 15: 0x14 bytes, the contents' first 0x154, from logic version 80
// their other 0x240, and from 41 the team that blew it up. Crates fall after a turn, a dying worm may leave one, and
// a worm that touches one takes what is in it.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/crate_kind.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <array>
#include <cstdint>

namespace wh::sim {

// Whether a crate's weapon is known, or drawn when a worm with the
// crate spy looks or the crate is taken or blown up.
enum class CrateReveal : std::int32_t {
    KNOWN = 0,
    FROM_CHOICES = 1,  // drawn from `choices` by weight
    FROM_BAG = 2,      // drawn from the crate bag
};

struct CrateChoice {
    ids::Weapon weapon;
    std::int32_t weight;
};

inline constexpr std::size_t CRATE_CHOICE_COUNT = 71;

struct CrateContents {
    // The team whose alliance a WEAPONS crate empties when taken.
    std::int32_t left_by;
    math::Fixed drop_x;
    math::Fixed drop_y;
    // Set on every message while the scheme drops several crates after a
    // shot (SettingsBlock::drops_after_shot) and its
    // SettingsBlock::emulation_bucket is not 4.
    std::uint32_t several_dropped;
    std::uint32_t seconds;   // with several_dropped, what a timed crate gives the manager
    CrateKind kind;
    std::int32_t amount;          // how many of the weapon
    ids::Weapon weapon;
    // A WEAPONS crate's count of each weapon.
    std::array<std::int32_t, CRATE_CHOICE_COUNT> weapons;
    std::int32_t health;          // what a HEALTH crate heals
    std::int32_t target;
    std::int32_t fall_speed;      // a TIMED crate's parachute slows less with it
    std::int32_t fuse_seconds;    // a TIMED crate's
    // The match ends (the game state becomes GameState::OVER) when it is gone.
    std::int32_t ends_match;
    // A mission counts it.
    std::int32_t counted;
    CrateReveal hidden;
    std::int32_t choice_count;
    std::array<CrateChoice, CRATE_CHOICE_COUNT> choices;
};

static_assert(sizeof(CrateContents) == 0x394);

struct CrateBlock {
    std::uint32_t blown_up;  // it is going off
    std::int32_t handle_slot;      // its slot in the entity-handle registry
    std::uint32_t bubble_phase;    // +0x4000 a frame while it sinks; a bubble each wrap
    // +1310 a frame while the parachute is not yet open.
    std::int32_t parachute_wait;
    std::int32_t fuse_ms;          // a TIMED crate's
    CrateContents contents;
    std::int32_t blown_up_by;      // the team of the explosion or push that set it off
};

static_assert(sizeof(CrateBlock) == 0x3AC);
static_assert(StreamBlock<CrateBlock>);

struct Crate {
    static constexpr KindTag KIND_TAG = KindTag::CRATE;
    StreamKeys keys;
    EntityBase entity;
    CrateBlock block;
};

}  // namespace wh::sim
