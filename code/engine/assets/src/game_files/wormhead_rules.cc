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
    FOG = 1,
    COMMUNITY = 2,
    REALTIME = 3,
    ZONE = 4,
    LAND = 5,
};

constexpr std::size_t FOG_LENGTH = 9;
constexpr std::size_t COMMUNITY_LENGTH = 3;
constexpr std::size_t RACE_LENGTH = 1;
constexpr std::size_t RACE_FINISH_LENGTH = 17;
constexpr std::size_t RECORD_HEAD = 2;
constexpr std::size_t INT_BYTES = 4;
constexpr std::size_t ZONE_WORDS = 6;
constexpr std::size_t ZONE_LENGTH = ZONE_WORDS * INT_BYTES;
constexpr std::size_t SHORT_BYTES = 2;
constexpr std::size_t LAND_LENGTH = 2 * SHORT_BYTES;
constexpr unsigned BYTE_BITS = 8;
constexpr std::uint8_t LAST_CRATE_RULE = static_cast<std::uint8_t>(WormheadCrateRule::HEALTH);
constexpr std::uint8_t LAST_TARGET_RULE = static_cast<std::uint8_t>(WormheadTargetRule::NOT_LAST);
constexpr std::uint8_t LAST_MODE = static_cast<std::uint8_t>(WormheadRealtimeMode::MOVE_AND_SHOOT);
constexpr std::uint16_t LAND_CELL = 8;
constexpr std::uint16_t LEAST_LAND_WIDTH = 1280;
constexpr std::uint16_t LEAST_LAND_HEIGHT = 480;
constexpr std::uint16_t MOST_LAND_WIDTH = 5760;
constexpr std::uint16_t MOST_LAND_HEIGHT = 2088;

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

void put_short(std::vector<std::uint8_t>& block, std::uint16_t value) {
    block.push_back(static_cast<std::uint8_t>(value));
    block.push_back(static_cast<std::uint8_t>(value >> BYTE_BITS));
}

std::uint16_t short_at(std::span<const std::uint8_t> bytes, std::size_t at) {
    return static_cast<std::uint16_t>(std::uint32_t{bytes[at]} | (std::uint32_t{bytes[at + 1]} << BYTE_BITS));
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

bool land_size_allowed(WormheadLandSize size) {
    return size.width % LAND_CELL == 0 && size.height % LAND_CELL == 0 && size.width >= LEAST_LAND_WIDTH &&
           size.width <= MOST_LAND_WIDTH && size.height >= LEAST_LAND_HEIGHT && size.height <= MOST_LAND_HEIGHT;
}

std::expected<WormheadFogRule, RulesProblem> read_fog(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != FOG_LENGTH) {
        return std::unexpected(RulesProblem::WRONG_LENGTH);
    }

    const auto line_of_sight = flag_of(bytes[2 * INT_BYTES]);
    if (!line_of_sight) {
        return std::unexpected(RulesProblem::OUT_OF_RANGE);
    }

    return WormheadFogRule{
        .radius = int_at(bytes, 0), .cell = int_at(bytes, INT_BYTES), .line_of_sight = *line_of_sight};
}

std::expected<WormheadCommunityRules, RulesProblem> read_community(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != COMMUNITY_LENGTH) {
        return std::unexpected(RulesProblem::WRONG_LENGTH);
    }

    const auto rope = flag_of(bytes[1]);
    if (bytes[0] > LAST_CRATE_RULE || !rope || bytes[2] > LAST_TARGET_RULE) {
        return std::unexpected(RulesProblem::OUT_OF_RANGE);
    }

    return WormheadCommunityRules{.crate_before_attack = static_cast<WormheadCrateRule>(bytes[0]),
                                  .attack_from_rope = *rope,
                                  .target = static_cast<WormheadTargetRule>(bytes[2])};
}

std::expected<WormheadRealtimeRule, RulesProblem> read_realtime(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != RACE_LENGTH && bytes.size() != RACE_FINISH_LENGTH) {
        return std::unexpected(RulesProblem::WRONG_LENGTH);
    }

    if (bytes[0] > LAST_MODE) {
        return std::unexpected(RulesProblem::OUT_OF_RANGE);
    }

    WormheadRealtimeRule rule{.mode = static_cast<WormheadRealtimeMode>(bytes[0])};
    if (bytes.size() == RACE_FINISH_LENGTH) {
        rule.finish = WormheadFinishZone{.left = int_at(bytes, 1),
                                         .top = int_at(bytes, 1 + INT_BYTES),
                                         .right = int_at(bytes, 1 + (2 * INT_BYTES)),
                                         .bottom = int_at(bytes, 1 + (3 * INT_BYTES))};
    }

    return rule;
}

std::expected<WormheadZoneRule, RulesProblem> read_zone(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != ZONE_LENGTH) {
        return std::unexpected(RulesProblem::WRONG_LENGTH);
    }

    return WormheadZoneRule{.first_turn = int_at(bytes, 0),
                            .every = int_at(bytes, INT_BYTES),
                            .steps = int_at(bytes, 2 * INT_BYTES),
                            .final_percent = int_at(bytes, 3 * INT_BYTES),
                            .water_turn = int_at(bytes, 4 * INT_BYTES),
                            .water_pixels = int_at(bytes, 5 * INT_BYTES)};
}

std::expected<WormheadLandSize, RulesProblem> read_land(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != LAND_LENGTH) {
        return std::unexpected(RulesProblem::WRONG_LENGTH);
    }

    const WormheadLandSize size{.width = short_at(bytes, 0), .height = short_at(bytes, SHORT_BYTES)};
    if (!land_size_allowed(size)) {
        return std::unexpected(RulesProblem::OUT_OF_RANGE);
    }

    return size;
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
    return rules.fog.has_value() || any_rule(rules.community) || rules.realtime.has_value() || rules.zone.has_value() ||
           rules.land.has_value();
}

std::expected<std::vector<std::uint8_t>, RulesProblem> write_wormhead_rules(const WormheadRules& rules) {
    std::vector<std::uint8_t> block{WORMHEAD_RULES_VERSION};

    if (rules.fog) {
        std::vector<std::uint8_t> bytes;
        put_int(bytes, rules.fog->radius);
        put_int(bytes, rules.fog->cell);
        bytes.push_back(static_cast<std::uint8_t>(rules.fog->line_of_sight ? 1 : 0));
        put_record(block, Kind::FOG, bytes);
    }

    if (any_rule(rules.community)) {
        put_record(block, Kind::COMMUNITY,
                   {static_cast<std::uint8_t>(rules.community.crate_before_attack),
                    static_cast<std::uint8_t>(rules.community.attack_from_rope ? 1 : 0),
                    static_cast<std::uint8_t>(rules.community.target)});
    }

    if (rules.realtime) {
        std::vector<std::uint8_t> bytes{static_cast<std::uint8_t>(rules.realtime->mode)};

        if (const auto& finish = rules.realtime->finish) {
            put_int(bytes, finish->left);
            put_int(bytes, finish->top);
            put_int(bytes, finish->right);
            put_int(bytes, finish->bottom);
        }

        put_record(block, Kind::REALTIME, bytes);
    }

    if (const auto& zone = rules.zone) {
        std::vector<std::uint8_t> bytes;

        for (const std::int32_t word :
             {zone->first_turn, zone->every, zone->steps, zone->final_percent, zone->water_turn, zone->water_pixels}) {
            put_int(bytes, word);
        }

        put_record(block, Kind::ZONE, bytes);
    }

    if (const auto& land = rules.land) {
        std::vector<std::uint8_t> bytes;
        put_short(bytes, land->width);
        put_short(bytes, land->height);
        put_record(block, Kind::LAND, bytes);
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
        case Kind::FOG:
            problem = take(rules.fog, read_fog(bytes));
            break;
        case Kind::COMMUNITY:
            problem = take(community, read_community(bytes));
            break;
        case Kind::REALTIME:
            problem = take(rules.realtime, read_realtime(bytes));
            break;
        case Kind::ZONE:
            problem = take(rules.zone, read_zone(bytes));
            break;
        case Kind::LAND:
            problem = take(rules.land, read_land(bytes));
            break;
        default:
            problem = RulesProblem::UNKNOWN_RULE;
            break;
        }

        if (problem) {
            return std::unexpected(*problem);
        }
    }

    rules.community = community.value_or(WormheadCommunityRules{});
    return rules;
}

}  // namespace wh::assets
