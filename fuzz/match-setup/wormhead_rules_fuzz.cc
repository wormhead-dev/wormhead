// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::match_setup's WORMHEAD rules parsing and
// conversion: a block reads and converts the same twice, an unreadable or
// unplayable block is refused with its own blocker, an active rule is never
// supported before Phase 1, and whether a game's rules can be played agrees
// with the match request parser.
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <span>

namespace assets = wh::assets;
namespace setup = wh::sim::setup;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    const auto parsed = wh::match_setup::parse_wormhead_rules(input);
    const auto again = wh::match_setup::parse_wormhead_rules(input);
    require(parsed == again);

    const auto for_match = wh::match_setup::wormhead_rules_for_match(input);
    require(wh::match_setup::plays_wormhead_rules(input) == for_match.has_value());

    if (!parsed) {
        require(parsed.error().blocker == setup::SetupBlocker::UNREADABLE_RULES ||
                parsed.error().blocker == setup::SetupBlocker::UNPLAYABLE_RULES);
        require(!for_match.has_value());
        require(for_match.error() == parsed.error());
    } else if (parsed->has_value()) {
        const wh::sim::WormheadRules& rules = **parsed;
        require(wh::sim::any_rule(rules));
        require(!wh::match_setup::supported_wormhead_rules(rules));
        require(!for_match.has_value());
        require(for_match.error().blocker == setup::SetupBlocker::UNPLAYABLE_RULES);
    } else {
        require(!for_match->has_value());
        require(wh::match_setup::supported_wormhead_rules(wh::sim::WormheadRules{}));
    }

    const auto read = assets::read_wormhead_rules(input);
    if (read) {
        const auto converted = wh::match_setup::wormhead_rules_of(*read);
        require(converted == wh::match_setup::wormhead_rules_of(*read));
        require(wh::match_setup::unplayable_wormhead_rules(converted) ==
                wh::match_setup::unplayable_wormhead_rules(wh::match_setup::wormhead_rules_of(*read)));
        require(wh::sim::any_rule(converted) == assets::any_rule(*read));
        if (!wh::sim::any_rule(converted)) {
            require(parsed.has_value());
            require(!parsed->has_value());
        }
    } else if (!input.empty()) {
        require(!parsed.has_value());
        require(parsed.error().blocker == setup::SetupBlocker::UNREADABLE_RULES);
    }

    return 0;
}
