// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::match_setup's WORMHEAD rules parsing and
// conversion: a block reads and converts the same twice, a block of a later
// version, an unreadable one and an unplayable one are each refused with a
// blocker of its own, active rules are played as they were read or refused when
// this version doesn't support them, and whether a game's rules can be played
// agrees with the match request parser.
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

bool same_region(const std::optional<wh::sim::WormheadMapRegion>& converted,
                 const std::optional<assets::WormheadMapRegion>& read) {
    if (converted.has_value() != read.has_value()) {
        return false;
    }

    if (!converted.has_value()) {
        return true;
    }

    const wh::sim::WormheadMapRegion& left = converted.value();
    const assets::WormheadMapRegion& right = read.value();
    return left.left == right.left && left.top == right.top && left.right == right.right && left.bottom == right.bottom;
}

// Compares the converted sim rules field by field against the decoded assets
// rules, including optional presence and rectangle coordinates.
void require_matches_assets(const wh::sim::WormheadRules& converted, const assets::WormheadRules& read) {
    require(static_cast<std::uint8_t>(converted.game_mode) == static_cast<std::uint8_t>(read.game_mode));
    require(static_cast<std::uint8_t>(converted.turn_mode) == static_cast<std::uint8_t>(read.turn_mode));
    require(static_cast<std::uint8_t>(converted.turn_end) == static_cast<std::uint8_t>(read.turn_end));
    require(converted.ghost_worms == read.ghost_worms);
    require(static_cast<std::uint8_t>(converted.community.crate_before_attack) ==
            static_cast<std::uint8_t>(read.community.crate_before_attack));
    require(converted.community.require_attack_from_rope == read.community.require_attack_from_rope);
    require(static_cast<std::uint8_t>(converted.community.attack_target) ==
            static_cast<std::uint8_t>(read.community.attack_target));
    require(same_region(converted.map.spawn_zone, read.map.spawn_zone));
    require(same_region(converted.map.finish_zone, read.map.finish_zone));

    require(converted.fog_of_war.has_value() == read.fog_of_war.has_value());
    if (converted.fog_of_war.has_value()) {
        const wh::sim::WormheadFogOfWarRule& fog = converted.fog_of_war.value();
        const assets::WormheadFogOfWarRule& expected = read.fog_of_war.value();
        require(fog.radius == expected.radius);
        require(fog.cell_size == expected.cell_size);
        require(fog.line_of_sight == expected.line_of_sight);
    }

    require(converted.rising_water.has_value() == read.rising_water.has_value());
    if (converted.rising_water.has_value()) {
        const wh::sim::WormheadRisingWaterRule& water = converted.rising_water.value();
        const assets::WormheadRisingWaterRule& expected = read.rising_water.value();
        require(water.first_turn == expected.first_turn);
        require(water.interval == expected.interval);
        require(water.rise_pixels == expected.rise_pixels);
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
            const bool later_version = read.error() == assets::RulesProblem::OTHER_VERSION ||
                                       read.error() == assets::RulesProblem::UNKNOWN_RULE;
            require(!parsed.has_value());
            if (!parsed) {
                require(parsed.error().blocker ==
                        (later_version ? setup::SetupBlocker::NEWER_RULES : setup::SetupBlocker::UNREADABLE_RULES));
                require(!for_match.has_value());
                if (!for_match) {
                    require(for_match.error() == parsed.error());
                }
            }
        }
        return 0;
    }

    const wh::sim::WormheadRules converted = wh::match_setup::wormhead_rules_of(*read);
    require_matches_assets(converted, *read);
    require(wh::sim::any_rule(converted) == assets::any_rule(*read));
    const auto unplayable = wh::match_setup::unplayable_wormhead_rules(converted);
    if (unplayable) {
        require(!parsed.has_value());
        if (!parsed) {
            require(parsed.error() == unplayable.value());
            require(!for_match.has_value());
            if (!for_match) {
                require(for_match.error() == unplayable.value());
            }
        }
    } else if (!wh::sim::any_rule(converted)) {
        require(parsed.has_value());
        if (parsed) {
            require(!parsed.value().has_value());
        }
        require(for_match.has_value());
        if (for_match) {
            require(!for_match.value().has_value());
        }
        require(wh::match_setup::supported_wormhead_rules(converted));
    } else {
        require(parsed.has_value());
        if (parsed) {
            require(parsed.value().has_value());
            if (parsed.value().has_value()) {
                require_matches_assets(parsed.value().value(), *read);
                require(parsed.value().value() == converted);
            }
        }
        if (wh::match_setup::supported_wormhead_rules(converted)) {
            require(for_match.has_value());
            require(for_match.value() == std::optional{converted});
        } else {
            require(!for_match.has_value());
            require(for_match.error().blocker == setup::SetupBlocker::UNPLAYABLE_RULES);
            require(for_match.error().detail == "WORMHEAD rules this version doesn't play yet");
        }
    }

    return 0;
}
