// SPDX-License-Identifier: GPL-3.0-or-later
// The straight runs of the scheme's expansion: each a list of stores
// into the settings block's weapon parameters, in WA.exe's order, that
// scheme_expansion.cc applies between the branches.
#pragma once

#include <cstdint>
#include <span>

namespace wh::sim::setup::expansion {

// Which of the four strength tables a scaled store reads (for logic 29 the
// first two are one table).
enum class Tier : std::uint8_t {
    A,
    B,
    C,
    D,
};

enum class Source : std::uint8_t {
    CONSTANT,  // the value
    COPY,      // the scheme's byte, word or dword at `scheme`
    TIMES_20,  // the scheme's byte times 20, as a byte
    SCALED,    // the strength the scheme's byte indexes (signed), times `value`, divided by 100
};

struct Store {
    std::uint16_t parameter = 0;  // the weapon parameter written
    std::uint8_t width = 1;    // bytes stored: the low bytes of the value
    Source source = Source::CONSTANT;
    std::uint16_t scheme = 0;  // the scheme byte read
    Tier tier = Tier::A;
    std::int32_t value = 0;  // the constant, or the percentage
};

// The runs, named by what decides the branch after them.
struct Runs {
    std::span<const Store> opening;
    std::span<const Store> upgraded_grenade_1;        // with scheme byte 0x1E
    std::span<const Store> before_logic_split;        // up to the first logic < -2 split
    std::span<const Store> after_logic_split;         // between the two splits
    std::span<const Store> after_second_split;
    std::span<const Store> upgraded_grenade_2;        // with scheme byte 0x1E
    std::span<const Store> before_upgraded_banana;
    std::span<const Store> upgraded_banana;           // with scheme byte 0x20
    std::span<const Store> before_upgraded_shotgun;
    std::span<const Store> upgraded_shotgun;          // with scheme byte 0x1F
    std::span<const Store> before_drop_word;          // up to the word at SettingsBlock::girder_reach
    std::span<const Store> before_strength_switch;    // up to the switch on scheme byte 0x85
    std::span<const Store> before_strength_clamp;     // up to the clamped index at parameter 0x12A
    std::span<const Store> before_upgraded_longbow;
    std::span<const Store> upgraded_longbow;          // with scheme byte 0x21
    std::span<const Store> before_fuse_minimum;       // up to parameter 0x164
    std::span<const Store> closing;                   // up to parameter 0x16C
};

[[nodiscard]] const Runs& runs();

}  // namespace wh::sim::setup::expansion
