// SPDX-License-Identifier: GPL-3.0-or-later
// One participant record of the match settings block (0x50 bytes per
// participant, 13 of them): a machine in the match with the version it
// plays. The match's teams and scheme setup copies it from a player slot; the
// participant rules and the land generator's
// gates read the versions, each at the width given here.
#pragma once

#include <wh/sim/checksum/stream_block.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct Participant {
    // The player's name, 16 bytes and a terminator (strncpy;
    // 17 raw bytes below logic 10).
    std::array<std::uint8_t, 17> name{};
    // The version record the scheme reader parses, copied whole.
    std::array<std::uint8_t, 49> version_text{};
    std::array<std::uint8_t, 2> unused_1{};
    // The version the record names, 44 when it names none, or the
    // logic version when its build is negative too; compared signed
    // with -1.
    std::int32_t engine_version = 0;
    // The record's build; compared signed
    // with 29 and 370.
    std::int32_t build = 0;
    // The scheme reader's third value: the set of reaction texts the
    // participant uses, compared unsigned below 9 before its low byte
    // goes to, and against 3 and -1.
    std::int32_t message_set = 0;

    friend bool operator==(const Participant&, const Participant&) = default;
};

static_assert(sizeof(Participant) == 0x50);
static_assert(StreamBlock<Participant>);
static_assert(offsetof(Participant, version_text) == 0x11 && offsetof(Participant, engine_version) == 0x44 &&
              offsetof(Participant, build) == 0x48 && offsetof(Participant, message_set) == 0x4C);

}  // namespace wh::sim
