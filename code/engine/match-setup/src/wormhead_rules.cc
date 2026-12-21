// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/wormhead_rules.hh>

#include <utility>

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

constexpr setup::SetupStop UNREADABLE{.blocker = setup::SetupBlocker::UNREADABLE_RULES,
                                      .detail = "the WORMHEAD rules block doesn't read"};

std::optional<sim::WormheadMapRegion> region_of(const std::optional<assets::WormheadMapRegion>& region) {
    if (!region) {
        return std::nullopt;
    }

    return sim::WormheadMapRegion{
        .left = region->left, .top = region->top, .right = region->right, .bottom = region->bottom};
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

std::optional<setup::SetupStop> unplayable_wormhead_rules(const sim::WormheadRules& rules) {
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
        return std::unexpected(UNREADABLE);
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

bool supported_wormhead_rules(const sim::WormheadRules& rules) { return !sim::any_rule(rules); }

std::expected<std::optional<sim::WormheadRules>, setup::SetupStop> wormhead_rules_for_match(
    std::span<const std::uint8_t> block) {
    auto parsed = parse_wormhead_rules(block);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }

    const sim::WormheadRules rules = parsed->value_or(sim::WormheadRules{});
    if (!supported_wormhead_rules(rules)) {
        return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::UNPLAYABLE_RULES,
                                                .detail = "WORMHEAD rules this version doesn't play yet"});
    }

    return parsed;
}

bool plays_wormhead_rules(std::span<const std::uint8_t> block) {
    if (block.empty()) {
        return true;
    }

    return wormhead_rules_for_match(block).has_value();
}

}  // namespace wh::match_setup
