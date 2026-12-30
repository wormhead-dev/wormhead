// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/wormhead_rules.hh>

#include <wormhead_apply.hh>

#include <wh/sim/state/rules.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <utility>
#include <vector>

namespace wh::match_setup {

namespace {

namespace setup = sim::setup;

// The simulation's enums mirror wh-assets' values, which the conversion casts.
static_assert(std::to_underlying(assets::WormheadGameMode::STANDARD) ==
              std::to_underlying(sim::WormheadGameMode::STANDARD));
static_assert(std::to_underlying(assets::WormheadGameMode::RACE) == std::to_underlying(sim::WormheadGameMode::RACE));
static_assert(std::to_underlying(assets::WormheadTurnMode::SEQUENTIAL) ==
              std::to_underlying(sim::WormheadTurnMode::SEQUENTIAL));
static_assert(std::to_underlying(assets::WormheadTurnMode::SIMULTANEOUS) ==
              std::to_underlying(sim::WormheadTurnMode::SIMULTANEOUS));
static_assert(std::to_underlying(assets::WormheadTurnEndPolicy::IMMEDIATE) ==
              std::to_underlying(sim::WormheadTurnEndPolicy::IMMEDIATE));
static_assert(std::to_underlying(assets::WormheadTurnEndPolicy::SETTLE) ==
              std::to_underlying(sim::WormheadTurnEndPolicy::SETTLE));
static_assert(std::to_underlying(assets::WormheadCrateBeforeAttack::OFF) ==
              std::to_underlying(sim::WormheadCrateBeforeAttack::OFF));
static_assert(std::to_underlying(assets::WormheadCrateBeforeAttack::ANY) ==
              std::to_underlying(sim::WormheadCrateBeforeAttack::ANY));
static_assert(std::to_underlying(assets::WormheadCrateBeforeAttack::WEAPON) ==
              std::to_underlying(sim::WormheadCrateBeforeAttack::WEAPON));
static_assert(std::to_underlying(assets::WormheadCrateBeforeAttack::HEALTH) ==
              std::to_underlying(sim::WormheadCrateBeforeAttack::HEALTH));
static_assert(std::to_underlying(assets::WormheadAttackTargetRule::OFF) ==
              std::to_underlying(sim::WormheadAttackTargetRule::OFF));
static_assert(std::to_underlying(assets::WormheadAttackTargetRule::LEADER) ==
              std::to_underlying(sim::WormheadAttackTargetRule::LEADER));
static_assert(std::to_underlying(assets::WormheadAttackTargetRule::NOT_LAST) ==
              std::to_underlying(sim::WormheadAttackTargetRule::NOT_LAST));

// Why a block doesn't read: a later version of WORMHEAD wrote it, or it is
// damaged.
setup::SetupStop unread(assets::RulesProblem problem) {
    if (problem == assets::RulesProblem::OTHER_VERSION || problem == assets::RulesProblem::UNKNOWN_RULE) {
        return {.blocker = setup::SetupBlocker::NEWER_RULES,
                .detail = "the WORMHEAD rules block is of a version this build doesn't read"};
    }

    return {.blocker = setup::SetupBlocker::UNREADABLE_RULES, .detail = "the WORMHEAD rules block doesn't read"};
}

std::optional<sim::WormheadMapRegion> region_of(const std::optional<assets::WormheadMapRegion>& region) {
    if (!region) {
        return std::nullopt;
    }

    return sim::WormheadMapRegion{
        .left = region->left, .top = region->top, .right = region->right, .bottom = region->bottom};
}

std::optional<assets::WormheadMapRegion> block_region_of(const std::optional<sim::WormheadMapRegion>& region) {
    if (!region) {
        return std::nullopt;
    }

    return assets::WormheadMapRegion{
        .left = region->left, .top = region->top, .right = region->right, .bottom = region->bottom};
}

bool valid_region(const sim::WormheadMapRegion& region) {
    return region.left >= 0 && region.top >= 0 && region.right > region.left && region.bottom > region.top;
}

}  // namespace

sim::WormheadRules wormhead_rules_of(const assets::WormheadRules& rules) {
    sim::WormheadRules converted{
        .game_mode = static_cast<sim::WormheadGameMode>(std::to_underlying(rules.game_mode)),
        .turn_mode = static_cast<sim::WormheadTurnMode>(std::to_underlying(rules.turn_mode)),
        .turn_end = static_cast<sim::WormheadTurnEndPolicy>(std::to_underlying(rules.turn_end)),
        .ghost_worms = rules.ghost_worms,
        .community =
            {
                .crate_before_attack = static_cast<sim::WormheadCrateBeforeAttack>(
                    std::to_underlying(rules.community.crate_before_attack)),
                .require_attack_from_rope = rules.community.require_attack_from_rope,
                .attack_target =
                    static_cast<sim::WormheadAttackTargetRule>(std::to_underlying(rules.community.attack_target)),
            },
        .map =
            {
                .spawn_zone = region_of(rules.map.spawn_zone),
                .finish_zone = region_of(rules.map.finish_zone),
            },
        .fog_of_war = std::nullopt,
        .rising_water = std::nullopt,
    };

    if (rules.fog_of_war) {
        converted.fog_of_war = sim::WormheadFogOfWarRule{.radius = rules.fog_of_war->radius,
                                                         .cell_size = rules.fog_of_war->cell_size,
                                                         .line_of_sight = rules.fog_of_war->line_of_sight};
    }

    if (rules.rising_water) {
        converted.rising_water = sim::WormheadRisingWaterRule{.first_turn = rules.rising_water->first_turn,
                                                              .interval = rules.rising_water->interval,
                                                              .rise_pixels = rules.rising_water->rise_pixels};
    }

    return converted;
}

std::optional<std::vector<std::uint8_t>> wormhead_rules_block(const sim::WormheadRules& rules) {
    assets::WormheadRules converted{
        .game_mode = static_cast<assets::WormheadGameMode>(std::to_underlying(rules.game_mode)),
        .turn_mode = static_cast<assets::WormheadTurnMode>(std::to_underlying(rules.turn_mode)),
        .turn_end = static_cast<assets::WormheadTurnEndPolicy>(std::to_underlying(rules.turn_end)),
        .ghost_worms = rules.ghost_worms,
        .community =
            {
                .crate_before_attack = static_cast<assets::WormheadCrateBeforeAttack>(
                    std::to_underlying(rules.community.crate_before_attack)),
                .require_attack_from_rope = rules.community.require_attack_from_rope,
                .attack_target =
                    static_cast<assets::WormheadAttackTargetRule>(std::to_underlying(rules.community.attack_target)),
            },
        .map =
            {
                .spawn_zone = block_region_of(rules.map.spawn_zone),
                .finish_zone = block_region_of(rules.map.finish_zone),
            },
        .fog_of_war = std::nullopt,
        .rising_water = std::nullopt,
    };

    if (rules.fog_of_war) {
        converted.fog_of_war = assets::WormheadFogOfWarRule{.radius = rules.fog_of_war->radius,
                                                            .cell_size = rules.fog_of_war->cell_size,
                                                            .line_of_sight = rules.fog_of_war->line_of_sight};
    }

    if (rules.rising_water) {
        converted.rising_water = assets::WormheadRisingWaterRule{.first_turn = rules.rising_water->first_turn,
                                                                 .interval = rules.rising_water->interval,
                                                                 .rise_pixels = rules.rising_water->rise_pixels};
    }

    auto block = assets::write_wormhead_rules(converted);
    if (!block) {
        return std::nullopt;
    }

    return std::move(*block);
}

std::optional<setup::SetupStop> unplayable_wormhead_rules(const sim::WormheadRules& rules) {
    // The schema's ranges: the assets reader checks them on bytes, and this
    // checks the same invariants on sim rules a caller constructed directly.
    if (std::to_underlying(rules.game_mode) > std::to_underlying(sim::WormheadGameMode::RACE)) {
        return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                .detail = "a game mode outside the schema"};
    }

    if (std::to_underlying(rules.turn_mode) > std::to_underlying(sim::WormheadTurnMode::SIMULTANEOUS)) {
        return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                .detail = "a turn mode outside the schema"};
    }

    if (std::to_underlying(rules.turn_end) > std::to_underlying(sim::WormheadTurnEndPolicy::SETTLE)) {
        return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                .detail = "a turn end outside the schema"};
    }

    if (std::to_underlying(rules.community.crate_before_attack) >
        std::to_underlying(sim::WormheadCrateBeforeAttack::HEALTH)) {
        return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                .detail = "a crate before attack rule outside the schema"};
    }

    if (std::to_underlying(rules.community.attack_target) >
        std::to_underlying(sim::WormheadAttackTargetRule::NOT_LAST)) {
        return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                .detail = "an attack target rule outside the schema"};
    }

    if (rules.map.spawn_zone && !valid_region(*rules.map.spawn_zone)) {
        return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                .detail = "a spawn zone outside the map or empty"};
    }

    if (rules.map.finish_zone && !valid_region(*rules.map.finish_zone)) {
        return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                .detail = "a finish zone outside the map or empty"};
    }

    if (rules.fog_of_war) {
        if (rules.fog_of_war->radius <= 0) {
            return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                    .detail = "fog of war without a positive radius"};
        }

        if (rules.fog_of_war->cell_size <= 0) {
            return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                    .detail = "fog of war without a positive cell size"};
        }
    }

    if (rules.rising_water) {
        if (rules.rising_water->first_turn < 0) {
            return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                    .detail = "rising water with a negative first turn"};
        }

        if (rules.rising_water->interval <= 0) {
            return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                    .detail = "rising water without a positive interval"};
        }

        if (rules.rising_water->rise_pixels <= 0) {
            return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                    .detail = "rising water without a positive rise"};
        }
    }

    if (rules.game_mode == sim::WormheadGameMode::RACE && !rules.map.finish_zone) {
        return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                .detail = "a race without a finish zone"};
    }

    if (rules.game_mode == sim::WormheadGameMode::STANDARD && rules.map.finish_zone) {
        return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                .detail = "a finish zone without a race"};
    }

    return std::nullopt;
}

std::expected<std::optional<sim::WormheadRules>, setup::SetupStop> parse_wormhead_rules(
    std::span<const std::uint8_t> block) {
    if (block.empty()) {
        return std::optional<sim::WormheadRules>{};
    }

    const auto read = assets::read_wormhead_rules(block);
    if (!read) {
        return std::unexpected(unread(read.error()));
    }

    const sim::WormheadRules rules = wormhead_rules_of(*read);
    if (const auto stop = unplayable_wormhead_rules(rules)) {
        return std::unexpected(*stop);
    }

    if (!sim::any_rule(rules)) {
        return std::optional<sim::WormheadRules>{};
    }

    return std::optional<sim::WormheadRules>{rules};
}

bool supported_wormhead_rules(const sim::WormheadRules& rules) {
    if (!sim::any_rule(rules)) {
        return true;
    }

    return rules.game_mode == sim::WormheadGameMode::STANDARD &&
           (rules.turn_mode == sim::WormheadTurnMode::SEQUENTIAL ||
            rules.turn_mode == sim::WormheadTurnMode::SIMULTANEOUS) &&
           (rules.turn_end == sim::WormheadTurnEndPolicy::SETTLE ||
            rules.turn_end == sim::WormheadTurnEndPolicy::IMMEDIATE) &&
           !rules.ghost_worms && !sim::any_rule(rules.community) && !rules.map.spawn_zone.has_value() &&
           !rules.map.finish_zone.has_value() && !rules.fog_of_war.has_value() && !rules.rising_water.has_value();
}

std::optional<setup::SetupStop> playable_wormhead_rules(const sim::WormheadRules& rules) {
    if (const auto stop = unplayable_wormhead_rules(rules)) {
        return stop;
    }

    if (!supported_wormhead_rules(rules)) {
        return setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                .detail = "WORMHEAD rules this version doesn't play yet"};
    }

    return std::nullopt;
}

std::expected<std::optional<sim::WormheadRules>, setup::SetupStop> wormhead_rules_for_match(
    std::span<const std::uint8_t> block) {
    auto parsed = parse_wormhead_rules(block);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }

    const sim::WormheadRules rules = parsed->value_or(sim::WormheadRules{});
    if (const auto stop = playable_wormhead_rules(rules)) {
        return std::unexpected(*stop);
    }

    return parsed;
}

void apply_wormhead_rules(sim::setup::BuiltMatch& built, const sim::WormheadRules& rules) {
    if (!sim::any_rule(rules)) {
        return;
    }

    built.settings.logic_version = sim::WORMHEAD_LOGIC_VERSION;
    built.state.settings.logic_version = sim::WORMHEAD_LOGIC_VERSION;
    built.state.wormhead_rules = rules;
    if (sim::simultaneous_active(built.state)) {
        sim::enable_simultaneous_turns(built.state);
    }
}

bool plays_wormhead_rules(std::span<const std::uint8_t> block) {
    if (block.empty()) {
        return true;
    }

    return wormhead_rules_for_match(block).has_value();
}

bool asks_simultaneous_turns(std::span<const std::uint8_t> block) {
    const auto rules = parse_wormhead_rules(block);
    return rules && rules->has_value() && (*rules)->turn_mode == sim::WormheadTurnMode::SIMULTANEOUS;
}

}  // namespace wh::match_setup
