// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/wormhead_rules.hh>

#include <wh/sim/checksum/match_checksum.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace wh::match_setup {

namespace {

WormheadRules to_sim(const assets::WormheadRules& block) {
    WormheadRules rules;

    if (block.realtime) {
        sim::RealtimeRule realtime{.mode =
                                       static_cast<sim::RealtimeMode>(static_cast<std::uint8_t>(block.realtime->mode))};
        if (block.realtime->finish) {
            realtime.finish = sim::FinishZone{.left = block.realtime->finish->left,
                                              .top = block.realtime->finish->top,
                                              .right = block.realtime->finish->right,
                                              .bottom = block.realtime->finish->bottom};
        }

        rules.realtime = realtime;
    }

    if (block.zone) {
        rules.zone = sim::ZoneRule{.first_turn = block.zone->first_turn,
                                   .every = block.zone->every,
                                   .steps = block.zone->steps,
                                   .final_percent = block.zone->final_percent,
                                   .water_turn = block.zone->water_turn,
                                   .water_pixels = block.zone->water_pixels};
    }

    return rules;
}

assets::WormheadRules to_block(const WormheadRules& rules) {
    assets::WormheadRules block;

    if (rules.realtime) {
        assets::WormheadRealtimeRule realtime{
            .mode = static_cast<assets::WormheadRealtimeMode>(static_cast<std::uint8_t>(rules.realtime->mode))};
        if (rules.realtime->finish) {
            realtime.finish = assets::WormheadFinishZone{.left = rules.realtime->finish->left,
                                                         .top = rules.realtime->finish->top,
                                                         .right = rules.realtime->finish->right,
                                                         .bottom = rules.realtime->finish->bottom};
        }

        block.realtime = realtime;
    }

    if (rules.zone) {
        block.zone = assets::WormheadZoneRule{.first_turn = rules.zone->first_turn,
                                              .every = rules.zone->every,
                                              .steps = rules.zone->steps,
                                              .final_percent = rules.zone->final_percent,
                                              .water_turn = rules.zone->water_turn,
                                              .water_pixels = rules.zone->water_pixels};
    }

    return block;
}

}  // namespace

bool any_rule(const WormheadRules& rules) { return rules.realtime.has_value() || rules.zone.has_value(); }

std::vector<std::uint8_t> write_wormhead_rules(const WormheadRules& rules) {
    return assets::write_wormhead_rules(to_block(rules));
}

std::expected<WormheadRules, WormheadRulesProblem> read_wormhead_rules(std::span<const std::uint8_t> block) {
    const auto read = assets::read_wormhead_rules(block);
    if (!read) {
        return std::unexpected(read.error());
    }

    if (read->fog || assets::any_rule(read->community) || read->land) {
        return std::unexpected(UnplayableWormheadRules{});
    }

    return to_sim(*read);
}

void apply_wormhead_rules(SetUpMatch& set_up, const WormheadRules& rules) {
    sim::MatchState& state = set_up.built->state;
    if (rules.realtime) {
        sim::enable_realtime(state, *rules.realtime);
        set_up.start_checksum = sim::match_checksum(state);
    }

    if (rules.zone) {
        sim::enable_zone(state, *rules.zone);
        set_up.start_checksum = sim::match_checksum(state);
    }
}

}  // namespace wh::match_setup
