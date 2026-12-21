// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/wormhead_rules.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace wh::assets {

namespace {

// The records' kinds and lengths.
enum class Kind : std::uint8_t {
    GAME = 1,
    MAP = 2,
    COMMUNITY = 3,
    FOG = 4,
    WATER = 5,
};

constexpr std::size_t GAME_LENGTH = 4;
constexpr std::size_t COMMUNITY_LENGTH = 3;
constexpr std::size_t FOG_LENGTH = 9;
constexpr std::size_t WATER_LENGTH = 12;
constexpr std::size_t RECORD_HEAD = 2;
constexpr std::size_t INT_BYTES = 4;
constexpr std::size_t REGION_WORDS = 4;
constexpr std::size_t REGION_LENGTH = REGION_WORDS * INT_BYTES;
constexpr std::size_t MAP_FLAGS_LENGTH = 1;
constexpr unsigned BYTE_BITS = 8;
constexpr std::uint8_t SPAWN_FLAG = 1;
constexpr std::uint8_t FINISH_FLAG = 2;
constexpr std::uint8_t MAP_FLAGS = SPAWN_FLAG | FINISH_FLAG;
constexpr std::uint8_t LAST_GAME_MODE = static_cast<std::uint8_t>(WormheadGameMode::BATTLE_ROYALE);
constexpr std::uint8_t LAST_TURN_MODE = static_cast<std::uint8_t>(WormheadTurnMode::SIMULTANEOUS);
constexpr std::uint8_t LAST_TURN_END = static_cast<std::uint8_t>(WormheadTurnEndPolicy::SETTLE);
constexpr std::uint8_t LAST_CRATE_RULE = static_cast<std::uint8_t>(WormheadCrateBeforeAttack::HEALTH);
constexpr std::uint8_t LAST_TARGET_RULE = static_cast<std::uint8_t>(WormheadAttackTargetRule::NOT_LAST);

void put_int(std::vector<std::uint8_t>& block, std::int32_t value) {
    const auto bits = static_cast<std::uint32_t>(value);
    for (std::size_t at = 0; at < INT_BYTES; ++at) {
        block.push_back(static_cast<std::uint8_t>(bits >> (at * BYTE_BITS)));
    }
}

std::int32_t int_at(std::span<const std::uint8_t> bytes, std::size_t at) {
    std::uint32_t bits = 0;
    for (std::size_t each = 0; each < INT_BYTES; ++each) {
        bits |= std::uint32_t{bytes[at + each]} << (each * BYTE_BITS);
    }

    return static_cast<std::int32_t>(bits);
}

void put_region(std::vector<std::uint8_t>& bytes, const WormheadMapRegion& region) {
    put_int(bytes, region.left);
    put_int(bytes, region.top);
    put_int(bytes, region.right);
    put_int(bytes, region.bottom);
}

WormheadMapRegion region_at(std::span<const std::uint8_t> bytes, std::size_t at) {
    return WormheadMapRegion{.left = int_at(bytes, at),
                             .top = int_at(bytes, at + INT_BYTES),
                             .right = int_at(bytes, at + (2 * INT_BYTES)),
                             .bottom = int_at(bytes, at + (3 * INT_BYTES))};
}

bool region_allowed(const WormheadMapRegion& region) {
    return region.left >= 0 && region.top >= 0 && region.right > region.left && region.bottom > region.top;
}

void put_record(std::vector<std::uint8_t>& block, Kind kind, const std::vector<std::uint8_t>& bytes) {
    block.push_back(static_cast<std::uint8_t>(kind));
    block.push_back(static_cast<std::uint8_t>(bytes.size()));
    block.insert(block.end(), bytes.begin(), bytes.end());
}

std::optional<bool> flag_of(std::uint8_t byte) {
    if (byte > 1) {
        return std::nullopt;
    }

    return byte == 1;
}

struct GameOptions {
    WormheadGameMode game_mode = WormheadGameMode::STANDARD;
    WormheadTurnMode turn_mode = WormheadTurnMode::SEQUENTIAL;
    WormheadTurnEndPolicy turn_end = WormheadTurnEndPolicy::SETTLE;
    bool ghost_worms = false;
};

std::expected<GameOptions, RulesProblem> read_game(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != GAME_LENGTH) {
        return std::unexpected(RulesProblem::WRONG_LENGTH);
    }

    const auto ghost_worms = flag_of(bytes[3]);
    if (bytes[0] > LAST_GAME_MODE || bytes[1] > LAST_TURN_MODE || bytes[2] > LAST_TURN_END || !ghost_worms) {
        return std::unexpected(RulesProblem::OUT_OF_RANGE);
    }

    return GameOptions{.game_mode = static_cast<WormheadGameMode>(bytes[0]),
                       .turn_mode = static_cast<WormheadTurnMode>(bytes[1]),
                       .turn_end = static_cast<WormheadTurnEndPolicy>(bytes[2]),
                       .ghost_worms = *ghost_worms};
}

std::expected<WormheadMapRules, RulesProblem> read_map(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) {
        return std::unexpected(RulesProblem::WRONG_LENGTH);
    }

    const std::uint8_t flags = bytes[0];
    if ((flags & static_cast<std::uint8_t>(~MAP_FLAGS)) != 0) {
        return std::unexpected(RulesProblem::OUT_OF_RANGE);
    }

    const std::size_t zones = (flags & SPAWN_FLAG) != 0 ? 1 : 0;
    const std::size_t zones_with_finish = zones + ((flags & FINISH_FLAG) != 0 ? 1 : 0);
    if (bytes.size() != MAP_FLAGS_LENGTH + (zones_with_finish * REGION_LENGTH)) {
        return std::unexpected(RulesProblem::WRONG_LENGTH);
    }

    WormheadMapRules rules;
    std::size_t at = MAP_FLAGS_LENGTH;
    if ((flags & SPAWN_FLAG) != 0) {
        const WormheadMapRegion spawn = region_at(bytes, at);
        if (!region_allowed(spawn)) {
            return std::unexpected(RulesProblem::OUT_OF_RANGE);
        }

        rules.spawn_zone = spawn;
        at += REGION_LENGTH;
    }

    if ((flags & FINISH_FLAG) != 0) {
        const WormheadMapRegion finish = region_at(bytes, at);
        if (!region_allowed(finish)) {
            return std::unexpected(RulesProblem::OUT_OF_RANGE);
        }

        rules.finish_zone = finish;
    }

    return rules;
}

std::expected<WormheadCommunityRules, RulesProblem> read_community(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != COMMUNITY_LENGTH) {
        return std::unexpected(RulesProblem::WRONG_LENGTH);
    }

    const auto rope = flag_of(bytes[1]);
    if (bytes[0] > LAST_CRATE_RULE || !rope || bytes[2] > LAST_TARGET_RULE) {
        return std::unexpected(RulesProblem::OUT_OF_RANGE);
    }

    return WormheadCommunityRules{.crate_before_attack = static_cast<WormheadCrateBeforeAttack>(bytes[0]),
                                  .require_attack_from_rope = *rope,
                                  .attack_target = static_cast<WormheadAttackTargetRule>(bytes[2])};
}

std::expected<WormheadFogOfWarRule, RulesProblem> read_fog(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != FOG_LENGTH) {
        return std::unexpected(RulesProblem::WRONG_LENGTH);
    }

    const auto line_of_sight = flag_of(bytes[2 * INT_BYTES]);
    if (int_at(bytes, 0) <= 0 || int_at(bytes, INT_BYTES) <= 0 || !line_of_sight) {
        return std::unexpected(RulesProblem::OUT_OF_RANGE);
    }

    return WormheadFogOfWarRule{
        .radius = int_at(bytes, 0), .cell_size = int_at(bytes, INT_BYTES), .line_of_sight = *line_of_sight};
}

std::expected<WormheadRisingWaterRule, RulesProblem> read_water(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != WATER_LENGTH) {
        return std::unexpected(RulesProblem::WRONG_LENGTH);
    }

    WormheadRisingWaterRule rule{.first_turn = int_at(bytes, 0),
                                 .interval = int_at(bytes, INT_BYTES),
                                 .rise_pixels = int_at(bytes, 2 * INT_BYTES)};
    if (rule.first_turn < 0 || rule.interval <= 0 || rule.rise_pixels <= 0) {
        return std::unexpected(RulesProblem::OUT_OF_RANGE);
    }

    return rule;
}

// A record's rule taken into `into`, unless the record is the kind's second.
template <typename Rule>
std::optional<RulesProblem> take(std::optional<Rule>& into, const std::expected<Rule, RulesProblem>& read) {
    if (into) {
        return RulesProblem::TWICE;
    }

    if (!read) {
        return read.error();
    }

    into = *read;
    return std::nullopt;
}

}  // namespace

bool any_rule(const WormheadRules& rules) {
    return rules.game_mode != WormheadGameMode::STANDARD || rules.turn_mode != WormheadTurnMode::SEQUENTIAL ||
           rules.turn_end != WormheadTurnEndPolicy::SETTLE || rules.ghost_worms || any_rule(rules.community) ||
           rules.map.spawn_zone.has_value() || rules.map.finish_zone.has_value() || rules.fog_of_war.has_value() ||
           rules.rising_water.has_value();
}

std::expected<std::vector<std::uint8_t>, RulesProblem> write_wormhead_rules(const WormheadRules& rules) {
    std::vector<std::uint8_t> block{WORMHEAD_RULES_VERSION};

    if (rules.game_mode != WormheadGameMode::STANDARD || rules.turn_mode != WormheadTurnMode::SEQUENTIAL ||
        rules.turn_end != WormheadTurnEndPolicy::SETTLE || rules.ghost_worms) {
        put_record(block, Kind::GAME,
                   {static_cast<std::uint8_t>(rules.game_mode), static_cast<std::uint8_t>(rules.turn_mode),
                    static_cast<std::uint8_t>(rules.turn_end), static_cast<std::uint8_t>(rules.ghost_worms ? 1 : 0)});
    }

    if (rules.map.spawn_zone || rules.map.finish_zone) {
        std::uint8_t flags = 0;
        if (rules.map.spawn_zone) {
            flags |= SPAWN_FLAG;
        }
        if (rules.map.finish_zone) {
            flags |= FINISH_FLAG;
        }

        std::vector<std::uint8_t> bytes{flags};
        if (rules.map.spawn_zone) {
            put_region(bytes, *rules.map.spawn_zone);
        }
        if (rules.map.finish_zone) {
            put_region(bytes, *rules.map.finish_zone);
        }

        put_record(block, Kind::MAP, bytes);
    }

    if (any_rule(rules.community)) {
        put_record(block, Kind::COMMUNITY,
                   {static_cast<std::uint8_t>(rules.community.crate_before_attack),
                    static_cast<std::uint8_t>(rules.community.require_attack_from_rope ? 1 : 0),
                    static_cast<std::uint8_t>(rules.community.attack_target)});
    }

    if (const auto& fog = rules.fog_of_war) {
        std::vector<std::uint8_t> bytes;
        put_int(bytes, fog->radius);
        put_int(bytes, fog->cell_size);
        bytes.push_back(static_cast<std::uint8_t>(fog->line_of_sight ? 1 : 0));
        put_record(block, Kind::FOG, bytes);
    }

    if (const auto& water = rules.rising_water) {
        std::vector<std::uint8_t> bytes;
        put_int(bytes, water->first_turn);
        put_int(bytes, water->interval);
        put_int(bytes, water->rise_pixels);
        put_record(block, Kind::WATER, bytes);
    }

    if (const auto read = read_wormhead_rules(block); !read) {
        return std::unexpected(read.error());
    }

    return block;
}

std::expected<WormheadRules, RulesProblem> read_wormhead_rules(std::span<const std::uint8_t> block) {
    if (block.empty()) {
        return std::unexpected(RulesProblem::EMPTY);
    }

    if (block[0] != WORMHEAD_RULES_VERSION) {
        return std::unexpected(RulesProblem::OTHER_VERSION);
    }

    WormheadRules rules;
    std::optional<GameOptions> game;
    std::optional<WormheadMapRules> map;
    std::optional<WormheadCommunityRules> community;

    for (std::size_t at = 1; at < block.size();) {
        if (block.size() - at < RECORD_HEAD || block.size() - at - RECORD_HEAD < block[at + 1]) {
            return std::unexpected(RulesProblem::CUT_SHORT);
        }

        const auto kind = static_cast<Kind>(block[at]);
        const auto bytes = block.subspan(at + RECORD_HEAD, block[at + 1]);
        at += RECORD_HEAD + bytes.size();
        std::optional<RulesProblem> problem;

        switch (kind) {
        case Kind::GAME:
            problem = take(game, read_game(bytes));
            break;
        case Kind::MAP:
            problem = take(map, read_map(bytes));
            break;
        case Kind::COMMUNITY:
            problem = take(community, read_community(bytes));
            break;
        case Kind::FOG:
            problem = take(rules.fog_of_war, read_fog(bytes));
            break;
        case Kind::WATER:
            problem = take(rules.rising_water, read_water(bytes));
            break;
        default:
            problem = RulesProblem::UNKNOWN_RULE;
            break;
        }

        if (problem) {
            return std::unexpected(*problem);
        }
    }

    if (game) {
        rules.game_mode = game->game_mode;
        rules.turn_mode = game->turn_mode;
        rules.turn_end = game->turn_end;
        rules.ghost_worms = game->ghost_worms;
    }

    rules.map = map.value_or(WormheadMapRules{});
    rules.community = community.value_or(WormheadCommunityRules{});
    return rules;
}

}  // namespace wh::assets
