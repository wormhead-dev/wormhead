// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/quick_options.hh>

#include <rule_bytes.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/match_setup/scheme_rules.hh>

#include <cstdint>

namespace wh::match_setup {

namespace {

// The game options window's control each one is, with the same steps.
SchemeRule rule_of(QuickOption option) {
    switch (option) {
    case QuickOption::TURN_TIME:
        return SchemeRule::TURN_TIME;
    case QuickOption::ROUND_TIME:
        return SchemeRule::ROUND_TIME;
    case QuickOption::WINS:
        return SchemeRule::WINS;
    case QuickOption::WORM_SELECT:
        return SchemeRule::WORM_SELECT;
    case QuickOption::WORM_ENERGY:
        return SchemeRule::WORM_ENERGY;
    default:  // QuickOption::PLACING_WORMS
        return SchemeRule::PLACING_WORMS;
    }
}

}  // namespace

assets::SchemeOption scheme_option(QuickOption option) {
    switch (option) {
    case QuickOption::TURN_TIME:
        return assets::SchemeOption::TURN_TIME;
    case QuickOption::ROUND_TIME:
        return assets::SchemeOption::ROUND_TIME;
    case QuickOption::WINS:
        return assets::SchemeOption::NUMBER_OF_WINS;
    case QuickOption::WORM_SELECT:
        return assets::SchemeOption::WORM_SELECT;
    case QuickOption::WORM_ENERGY:
        return assets::SchemeOption::INITIAL_WORM_ENERGY;
    default:  // QuickOption::PLACING_WORMS
        return assets::SchemeOption::MANUAL_WORM_PLACEMENT;
    }
}

std::uint8_t step_quick_option(QuickOption option, std::uint8_t byte, StepWay way, StepEnds ends) {
    return steps::step_rule_byte(rule_of(option), byte, way, ends);
}

std::int32_t shown_quick_option(QuickOption option, std::uint8_t byte) {
    return steps::shown_rule_byte(rule_of(option), byte);
}

}  // namespace wh::match_setup
