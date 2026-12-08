// SPDX-License-Identifier: GPL-3.0-or-later
// A rule's step and shown value from its byte alone, which the quick options
// share with the game options window's rules (scheme_rules.cc).
#pragma once

#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>

#include <cstdint>

namespace wh::match_setup::steps {

// The rule's byte after a step `way` from `byte`, and the value its
// control shows for `byte` (scheme_rules.hh).
[[nodiscard]] std::uint8_t step_rule_byte(SchemeRule rule, std::uint8_t byte, StepWay way, StepEnds ends);
[[nodiscard]] std::int32_t shown_rule_byte(SchemeRule rule, std::uint8_t byte);

}  // namespace wh::match_setup::steps
