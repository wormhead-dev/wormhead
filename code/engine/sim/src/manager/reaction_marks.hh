// SPDX-License-Identifier: GPL-3.0-or-later
// The marks a team named with '!' speaks its reactions by: when the names
// are not plain, the game compiles one of nine sets of 22 templates into a
// count per reaction and the marks. A reaction of such a team takes the mark
// its draw picks: 1 clears the line queue for the line, 0 does not.
#pragma once

#include <wh/sim/state/rules.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

inline constexpr std::size_t REACTION_KINDS = 22;

struct ReactionMarks {
    std::uint8_t count = 0;
    std::array<std::uint8_t, 64> marks{};

    friend bool operator==(const ReactionMarks&, const ReactionMarks&) = default;
};

// Reaction `kind`'s marks (~ the reaction's trigger, 0..21) in message set
// `set`. The templates' codes: 1 and 2 are a mark of 0 and 1; 3 takes the
// next byte as a mark by the rules (conditional_reaction_marks) and skips
// it before; 4 skips to the next 7 by the rules (and the byte after it
// before), 5 the other way round; 6 takes the next byte unless the marks
// are short.
[[nodiscard]] ReactionMarks reaction_marks(std::uint8_t set, Rules rules, bool short_marks, std::size_t kind);

}  // namespace wh::sim
