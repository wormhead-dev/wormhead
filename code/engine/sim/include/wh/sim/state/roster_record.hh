// SPDX-License-Identifier: GPL-3.0-or-later
// One team's roster record in the match settings block (0xBB8 bytes per
// team, 6 of them), as the match's teams and scheme setup builds it from a team
// selector: the team's name, its pictures (palettes as RGB) and its worms.
// Each field has the width the match reads it at.
#pragma once

#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/roster_worm.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

// A palette of 256 RGB triples.
inline constexpr std::size_t ROSTER_PALETTE_BYTES = 0x300;
// A team's own gravestone, 24 x 32 pixels, and its flag, 20 x 17.
inline constexpr std::size_t ROSTER_GRAVE_BYTES = std::size_t{24} * 32;
inline constexpr std::size_t ROSTER_FLAG_BYTES = std::size_t{20} * 17;

struct RosterRecord {
    std::int8_t player = 0;  // its player, negative for none
    // The team selector's byte the one TeamChoice calls alliance;
    // `alliance` is its alliance numbered in order of appearance.
    std::uint8_t speech_bank = 0;
    std::uint8_t passive = 0;
    std::int8_t alliance = 0;
    std::uint8_t unused_1 = 0;
    // The rounds of this match its alliance has won, from the team
    // selector; the front end adds one to every team of the winner's alliance
    // and ends the match once the winner has the scheme's number of wins.
    std::uint8_t wins = 0;
    // The team's name, 16 bytes and a terminator; the roster builder
    // copies 16 (strncpy).
    std::array<std::uint8_t, 17> name{};
    std::uint8_t unused_2 = 0;
    // The gravestone plus one: a stock gravestone's number, or 0 for the
    // team's own picture.
    std::int32_t grave = 0;
    std::array<std::uint8_t, ROSTER_PALETTE_BYTES> grave_palette{};
    std::array<std::uint8_t, ROSTER_GRAVE_BYTES> grave_pixels{};
    std::array<std::uint8_t, ROSTER_PALETTE_BYTES> flag_palette{};
    std::array<std::uint8_t, ROSTER_FLAG_BYTES> flag_pixels{};
    // What the health bar's flames show: the owner's byte from WormNET,
    // sign-extended, for a match set up there; 0 otherwise.
    std::int32_t flames = 0;
    std::array<RosterWorm, 8> worms{};
    std::uint8_t worm_count = 0;
    std::array<std::uint8_t, 3> unused_3{};

    friend bool operator==(const RosterRecord&, const RosterRecord&) = default;
};

static_assert(sizeof(RosterRecord) == 0xBB8);
static_assert(StreamBlock<RosterRecord>);
static_assert(offsetof(RosterRecord, alliance) == 0x03 && offsetof(RosterRecord, name) == 0x06 &&
              offsetof(RosterRecord, grave) == 0x18 && offsetof(RosterRecord, grave_palette) == 0x1C &&
              offsetof(RosterRecord, grave_pixels) == 0x31C && offsetof(RosterRecord, flag_palette) == 0x61C &&
              offsetof(RosterRecord, flag_pixels) == 0x91C && offsetof(RosterRecord, flames) == 0xA70 &&
              offsetof(RosterRecord, worms) == 0xA74 && offsetof(RosterRecord, worm_count) == 0xBB4);

}  // namespace wh::sim
