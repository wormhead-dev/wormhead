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
    const auto parsed_again = wh::match_setup::parse_wormhead_rules(input);
    require(parsed == parsed_again);

    const auto for_match = wh::match_setup::wormhead_rules_for_match(input);
    const auto for_match_again = wh::match_setup::wormhead_rules_for_match(input);
    require(for_match == for_match_again);
    require(wh::match_setup::plays_wormhead_rules(input) == for_match.has_value());

    const auto read = assets::read_wormhead_rules(input);
    if (!read) {
        if (input.empty()) {
            require(parsed.has_value());
            if (parsed) {
                require(!parsed.value().has_value());
            }
            require(for_match.has_value());
            if (for_match) {
                require(!for_match.value().has_value());
            }
        } else {
            require(!parsed.has_value());
            if (!parsed) {
                require(parsed.error().blocker == setup::SetupBlocker::UNREADABLE_RULES);
                require(!for_match.has_value());
                if (!for_match) {
                    require(for_match.error() == parsed.error());
                }
            }
        }
        return 0;
    }

    const wh::sim::WormheadRules expected = wh::match_setup::wormhead_rules_of(*read);
    require(wh::sim::any_rule(expected) == assets::any_rule(*read));
    const auto unplayable = wh::match_setup::unplayable_wormhead_rules(expected);
    if (unplayable) {
        require(!parsed.has_value());
        if (!parsed) {
            require(parsed.error() == unplayable.value());
            require(!for_match.has_value());
            if (!for_match) {
                require(for_match.error() == unplayable.value());
            }
        }
    } else if (!wh::sim::any_rule(expected)) {
        require(parsed.has_value());
        if (parsed) {
            require(!parsed.value().has_value());
        }
        require(for_match.has_value());
        if (for_match) {
            require(!for_match.value().has_value());
        }
        require(wh::match_setup::supported_wormhead_rules(expected));
    } else {
        require(parsed.has_value());
        if (parsed) {
            require(parsed.value().has_value());
            if (parsed.value().has_value()) {
                require(parsed.value().value() == expected);
            }
        }
        require(!wh::match_setup::supported_wormhead_rules(expected));
        require(!for_match.has_value());
        if (!for_match) {
            require(for_match.error().blocker == setup::SetupBlocker::UNPLAYABLE_RULES);
            require(for_match.error().detail == "WORMHEAD rules this version doesn't play yet");
        }
    }

    return 0;
}
