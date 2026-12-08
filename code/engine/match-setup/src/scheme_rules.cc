// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/scheme_rules.hh>

#include <control_steps.hh>
#include <rule_bytes.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/sim/state/settings.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace wh::match_setup {

namespace {

// The number controls' presets, as the scheme dialog opens with them.
constexpr std::array<std::int32_t, 8> WORM_ENERGY_PRESETS{15, 30, 50, 75, 100, 150, 200, 250};
constexpr std::array<std::int32_t, 13> ROUND_TIME_PRESETS{-120, -90, -60, -30, 0, 5, 10, 15, 20, 25, 30, 60, 120};
constexpr std::array<std::int32_t, 8> TURN_TIME_PRESETS{-1, 15, 20, 30, 45, 60, 90, 120};
constexpr std::array<std::int32_t, 4> RETREAT_TIME_PRESETS{0, 3, 5, 10};
constexpr std::array<std::int32_t, 4> HOT_SEAT_DELAY_PRESETS{0, 5, 10, 15};
constexpr std::array<std::int32_t, 7> HEALTH_CRATE_ENERGY_PRESETS{25, 50, 75, 100, 150, 200, 250};

// The picture controls' stored bytes, a picture each.
constexpr std::array<std::int32_t, 2> OFF_ON{0, 1};
constexpr std::array<std::int32_t, 3> THREE_PICTURES{0, 1, 2};
constexpr std::array<std::int32_t, 4> FOUR_PICTURES{0, 1, 2, 3};
// Wins.
constexpr std::array<std::int32_t, 7> WINS_PICTURES{0, 1, 2, 3, 5, 7, 9};
constexpr std::array<std::int32_t, 3> WORM_SELECT_PICTURES{std::to_underlying(sim::WormSelect::IN_ORDER),
                                                           std::to_underlying(sim::WormSelect::CHOSEN),
                                                           std::to_underlying(sim::WormSelect::RANDOM)};
constexpr std::array<std::int32_t, 11> CRATE_CHANCES{0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100};
// The mine fuse's 4 is random.
constexpr std::array<std::int32_t, 5> MINE_FUSES{0, 1, 2, 3, 4};

// The no-crate chance's byte while the switch is off.
constexpr std::uint8_t AUTOMATIC = 0xFF;
// The switch's two pictures.
constexpr std::size_t AUTOMATIC_PICTURE = 0;
constexpr std::size_t SET_PICTURE = 1;
constexpr std::size_t NO_CRATE_CHANCE_OFFSET =
    assets::SCHEME_EXTENDED_OFFSET + std::to_underlying(assets::ExtendedOption::NO_CRATE_PROBABILITY);

// Hazardous objects: the kinds, the byte of each with 8 objects, and the
// count's index.
enum class Objects : std::uint8_t {
    NONE,
    MINES,
    OIL_DRUMS,
    BOTH,
};
constexpr std::size_t OBJECT_KINDS = 4;
constexpr std::array<std::uint8_t, OBJECT_KINDS> EIGHT_OBJECTS{0, 1, 2, 5};
// The count's index with 8 objects, and for a byte the control never writes.
constexpr std::int32_t DEFAULT_COUNT_INDEX = 8;
constexpr std::int32_t FIRST_COUNT = 1;
constexpr std::int32_t LAST_COUNT = 59;
constexpr std::int32_t COUNT_BY_FIVES = 30;
constexpr std::int32_t COUNT_BY_TENS = 44;
constexpr std::int32_t KIND_BITS = 3;
constexpr std::int32_t COUNT_SHIFT = 4;
constexpr std::int32_t COUNT_BIAS = 2;
// A mine fuse byte WA shows as itself; any other shows as 3.
constexpr std::int32_t ODD_FUSE = 3;

enum class Kind : std::uint8_t {
    PICTURE,
    NUMBER,
    SIGNED_NUMBER,
    // A picture control that shows its stored value, a percentage.
    CHANCE,
    SWITCH,
    OBJECT_KIND,
    OBJECT_COUNT,
    MINE_FUSE,
};

struct Control {
    // The no-crate controls' byte is an extended option's, which rule_offset
    // gives; their option is left at its first value and means nothing.
    assets::SchemeOption option{};
    Kind kind = Kind::PICTURE;
    std::span<const std::int32_t> values;
};

constexpr Control picture(assets::SchemeOption option, std::span<const std::int32_t> values) {
    return {.option = option, .kind = Kind::PICTURE, .values = values};
}

Control control_of(SchemeRule rule) {
    using assets::SchemeOption;
    switch (rule) {
    case SchemeRule::WORM_ENERGY:
        return {.option = SchemeOption::INITIAL_WORM_ENERGY, .kind = Kind::NUMBER, .values = WORM_ENERGY_PRESETS};
    case SchemeRule::WINS:
        return picture(SchemeOption::NUMBER_OF_WINS, WINS_PICTURES);
    case SchemeRule::WORM_SELECT:
        return picture(SchemeOption::WORM_SELECT, WORM_SELECT_PICTURES);
    case SchemeRule::PLACING_WORMS:
        return picture(SchemeOption::MANUAL_WORM_PLACEMENT, OFF_ON);
    case SchemeRule::ARTILLERY_MODE:
        return picture(SchemeOption::ARTILLERY_MODE, OFF_ON);
    case SchemeRule::STOCKPILING:
        return picture(SchemeOption::STOCKPILING, THREE_PICTURES);
    case SchemeRule::DONOR_CARDS:
        return picture(SchemeOption::DONOR_CARDS, OFF_ON);
    case SchemeRule::FALL_DAMAGE:
        return picture(SchemeOption::FALL_DAMAGE, OFF_ON);
    case SchemeRule::ROUND_TIME:
        return {.option = SchemeOption::ROUND_TIME, .kind = Kind::SIGNED_NUMBER, .values = ROUND_TIME_PRESETS};
    case SchemeRule::TURN_TIME:
        return {.option = SchemeOption::TURN_TIME, .kind = Kind::SIGNED_NUMBER, .values = TURN_TIME_PRESETS};
    case SchemeRule::RETREAT_TIME:
        return {.option = SchemeOption::RETREAT_TIME, .kind = Kind::NUMBER, .values = RETREAT_TIME_PRESETS};
    case SchemeRule::ROPE_RETREAT_TIME:
        return {.option = SchemeOption::ROPE_RETREAT_TIME, .kind = Kind::NUMBER, .values = RETREAT_TIME_PRESETS};
    case SchemeRule::HOT_SEAT_DELAY:
        return {.option = SchemeOption::HOT_SEAT_DELAY, .kind = Kind::NUMBER, .values = HOT_SEAT_DELAY_PRESETS};
    case SchemeRule::SHOW_ROUND_TIME:
        return picture(SchemeOption::DISPLAY_ROUND_TIME, OFF_ON);
    case SchemeRule::WEAPON_CRATES:
        return {.option = SchemeOption::WEAPON_CRATE_PROBABILITY, .kind = Kind::CHANCE, .values = CRATE_CHANCES};
    case SchemeRule::HEALTH_CRATES:
        return {.option = SchemeOption::HEALTH_CRATE_PROBABILITY, .kind = Kind::CHANCE, .values = CRATE_CHANCES};
    case SchemeRule::UTILITY_CRATES:
        return {.option = SchemeOption::UTILITY_CRATE_PROBABILITY, .kind = Kind::CHANCE, .values = CRATE_CHANCES};
    case SchemeRule::HEALTH_CRATE_ENERGY:
        return {
            .option = SchemeOption::HEALTH_CRATE_ENERGY, .kind = Kind::NUMBER, .values = HEALTH_CRATE_ENERGY_PRESETS};
    case SchemeRule::SET_NO_CRATE_CHANCE:
        return {.kind = Kind::SWITCH, .values = OFF_ON};
    case SchemeRule::NO_CRATE_CHANCE:
        return {.kind = Kind::CHANCE, .values = CRATE_CHANCES};
    case SchemeRule::OBJECTS:
        return {.option = SchemeOption::HAZARDOUS_OBJECTS, .kind = Kind::OBJECT_KIND, .values = {}};
    case SchemeRule::OBJECT_COUNT:
        return {.option = SchemeOption::HAZARDOUS_OBJECTS, .kind = Kind::OBJECT_COUNT, .values = {}};
    case SchemeRule::DUD_MINES:
        return picture(SchemeOption::DUD_MINES, OFF_ON);
    case SchemeRule::MINE_FUSE:
        return {.option = SchemeOption::MINE_DELAY, .kind = Kind::MINE_FUSE, .values = MINE_FUSES};
    case SchemeRule::SUDDEN_DEATH:
        return picture(SchemeOption::SUDDEN_DEATH, FOUR_PICTURES);
    case SchemeRule::WATER_RISE:
        return picture(SchemeOption::WATER_RISE_RATE, FOUR_PICTURES);
    default:  // SchemeRule::AUTOMATIC_REPLAYS
        return picture(SchemeOption::AUTOMATIC_REPLAYS, OFF_ON);
    }
}

// Hazardous objects as the control shows them: a kind and a count's index.
struct ObjectsShown {
    std::size_t kind = 0;
    std::int32_t index = DEFAULT_COUNT_INDEX;
};

ObjectsShown objects_of(std::uint8_t byte) {
    for (std::size_t kind = 0; kind < OBJECT_KINDS; ++kind) {
        if (byte == EIGHT_OBJECTS.at(kind)) {
            return {.kind = kind, .index = DEFAULT_COUNT_INDEX};
        }
    }

    const std::int32_t index = (byte / COUNT_SHIFT) - COUNT_BIAS;
    return {.kind = static_cast<std::size_t>(byte & KIND_BITS),
            .index = index >= FIRST_COUNT && index <= LAST_COUNT ? index : DEFAULT_COUNT_INDEX};
}

std::uint8_t objects_byte(const ObjectsShown& objects) {
    if (objects.index == DEFAULT_COUNT_INDEX) {
        return EIGHT_OBJECTS.at(objects.kind);
    }

    return static_cast<std::uint8_t>(static_cast<std::int32_t>(objects.kind) |
                                     (COUNT_SHIFT * (objects.index + COUNT_BIAS)));
}

// How many objects the count's index shows.
std::int32_t object_count(std::int32_t index) {
    constexpr std::int32_t FIVES_FROM = 120;
    constexpr std::int32_t TENS_FROM = 340;
    constexpr std::int32_t FIVE = 5;
    constexpr std::int32_t TEN = 10;
    if (index < COUNT_BY_FIVES) {
        return index;
    }

    return index < COUNT_BY_TENS ? (FIVE * index) - FIVES_FROM : (TEN * index) - TENS_FROM;
}

std::size_t mine_fuse_of(std::uint8_t byte) {
    const bool own = byte == 0 || byte == 1 || byte == 2 || byte == MINE_FUSES.back();
    return static_cast<std::size_t>(own ? static_cast<std::int32_t>(byte) : ODD_FUSE);
}

std::int32_t value_of(const Control& control, std::uint8_t byte) {
    return control.kind == Kind::SIGNED_NUMBER ? static_cast<std::int32_t>(static_cast<std::int8_t>(byte)) : byte;
}

bool has_mines(std::uint8_t objects) {
    const auto kind = static_cast<Objects>(objects_of(objects).kind);
    return kind == Objects::MINES || kind == Objects::BOTH;
}

std::uint8_t at(ConstSchemeBytes body, assets::SchemeOption option) { return body[std::to_underlying(option)]; }

}  // namespace

namespace steps {

std::uint8_t step_rule_byte(SchemeRule rule, std::uint8_t byte, StepWay way, StepEnds ends) {
    const Control control = control_of(rule);
    const std::int32_t value = value_of(control, byte);
    switch (control.kind) {
    case Kind::NUMBER:
    case Kind::SIGNED_NUMBER:
        return static_cast<std::uint8_t>(step_number(control.values, value, way, ends));
    case Kind::SWITCH: {
        const std::size_t set =
            step_index(byte == AUTOMATIC ? AUTOMATIC_PICTURE : SET_PICTURE, OFF_ON.size(), way, ends);
        if (set == AUTOMATIC_PICTURE) {
            return AUTOMATIC;
        }

        return byte == AUTOMATIC ? std::uint8_t{0} : byte;
    }
    case Kind::OBJECT_KIND: {
        ObjectsShown objects = objects_of(byte);
        objects.kind = step_index(objects.kind, OBJECT_KINDS, way, ends);
        return objects_byte(objects);
    }
    case Kind::OBJECT_COUNT: {
        ObjectsShown objects = objects_of(byte);
        objects.index = FIRST_COUNT + static_cast<std::int32_t>(step_index(
                                          static_cast<std::size_t>(objects.index - FIRST_COUNT),
                                          static_cast<std::size_t>(LAST_COUNT - FIRST_COUNT + 1), way, ends));
        return objects_byte(objects);
    }
    case Kind::MINE_FUSE:
        return static_cast<std::uint8_t>(step_index(mine_fuse_of(byte), MINE_FUSES.size(), way, ends));
    default:  // Kind::PICTURE, Kind::CHANCE
        break;
    }

    // The automatic no-crate chance has no control to step.
    if (rule == SchemeRule::NO_CRATE_CHANCE && byte == AUTOMATIC) {
        return byte;
    }

    return static_cast<std::uint8_t>(step_picture(control.values, value, way, ends));
}

std::int32_t shown_rule_byte(SchemeRule rule, std::uint8_t byte) {
    const Control control = control_of(rule);
    const std::int32_t value = value_of(control, byte);
    switch (control.kind) {
    case Kind::NUMBER:
    case Kind::SIGNED_NUMBER:
        return value;
    case Kind::CHANCE:
        return control.values[picture_of(control.values, value)];
    case Kind::SWITCH:
        return byte == AUTOMATIC ? static_cast<std::int32_t>(AUTOMATIC_PICTURE)
                                 : static_cast<std::int32_t>(SET_PICTURE);
    case Kind::OBJECT_KIND:
        return static_cast<std::int32_t>(objects_of(byte).kind);
    case Kind::OBJECT_COUNT:
        return object_count(objects_of(byte).index);
    case Kind::MINE_FUSE:
        return static_cast<std::int32_t>(mine_fuse_of(byte));
    default:  // Kind::PICTURE
        break;
    }

    return static_cast<std::int32_t>(picture_of(control.values, value));
}

}  // namespace steps

RuleGroup rule_group(SchemeRule rule) {
    if (rule <= SchemeRule::FALL_DAMAGE) {
        return RuleGroup::GAME;
    }

    if (rule <= SchemeRule::SHOW_ROUND_TIME) {
        return RuleGroup::TIME;
    }

    if (rule <= SchemeRule::NO_CRATE_CHANCE) {
        return RuleGroup::CRATES;
    }

    if (rule <= SchemeRule::MINE_FUSE) {
        return RuleGroup::OBJECTS;
    }

    return rule <= SchemeRule::WATER_RISE ? RuleGroup::SUDDEN_DEATH : RuleGroup::GENERAL;
}

std::size_t rule_offset(SchemeRule rule) {
    if (rule == SchemeRule::SET_NO_CRATE_CHANCE || rule == SchemeRule::NO_CRATE_CHANCE) {
        return NO_CRATE_CHANCE_OFFSET;
    }

    return std::to_underlying(control_of(rule).option);
}

void step_scheme_rule(SchemeBytes body, SchemeRule rule, StepWay way, StepEnds ends) {
    std::uint8_t& byte = body[rule_offset(rule)];
    byte = steps::step_rule_byte(rule, byte, way, ends);
}

std::int32_t shown_scheme_rule(ConstSchemeBytes body, SchemeRule rule) {
    return steps::shown_rule_byte(rule, body[rule_offset(rule)]);
}

bool scheme_rule_shown(ConstSchemeBytes body, SchemeRule rule) {
    using assets::SchemeOption;
    switch (rule) {
    case SchemeRule::NO_CRATE_CHANCE:
        return body[NO_CRATE_CHANCE_OFFSET] != AUTOMATIC;
    case SchemeRule::OBJECT_COUNT:
        return static_cast<Objects>(objects_of(at(body, SchemeOption::HAZARDOUS_OBJECTS)).kind) != Objects::NONE;
    case SchemeRule::DUD_MINES:
    case SchemeRule::MINE_FUSE:
        return has_mines(at(body, SchemeOption::HAZARDOUS_OBJECTS));
    case SchemeRule::WATER_RISE:
        return at(body, SchemeOption::SUDDEN_DEATH) != 0;
    default:
        return true;
    }
}

}  // namespace wh::match_setup
