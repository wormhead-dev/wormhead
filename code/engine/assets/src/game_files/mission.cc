// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/mission.hh>

#include <game_files/mission_data.hh>

#include <wh/assets/game_files/builtin_schemes.hh>

#include <algorithm>
#include <bit>
#include <format>
#include <utility>

namespace wh::assets {

namespace {

// Defaults WA.exe passes that are not 0 (docs/formats/assets/missions.md 6.2).
constexpr std::int32_t DEFAULT_MISSION_NUMBER = -1;
constexpr std::int32_t DEFAULT_TEAMS = 1;
constexpr std::int32_t DEFAULT_SKILL = 50;
constexpr std::int32_t DEFAULT_ALLIANCE = 1;
constexpr std::int32_t DEFAULT_WORM_COUNT = 1;
constexpr std::int32_t DEFAULT_ENERGY = 100;
constexpr std::int32_t DEFAULT_GIRDER_RADIUS = 400;
constexpr std::int32_t DEFAULT_JET_PACK_TIME = 20;
constexpr std::int32_t DEFAULT_TIMER_WAITS = 1;
constexpr std::int32_t DEFAULT_MUSIC = -1;
constexpr std::int32_t DEFAULT_CRATE_CONTENTS = 1;
constexpr std::int32_t DEFAULT_CRATE_AMMO = 1;
constexpr std::int32_t DEFAULT_HEALTH = 15;
constexpr std::string_view NO_LAND = "none";
constexpr std::uint32_t MAX_SKILL = 100;
constexpr std::uint32_t WINNING_CONDITION_COUNT = 4;
constexpr std::uint32_t TARGET_TYPE_COUNT = 2;
// The win rules a mission sets, as wh-sim's WinCondition
// names them.
constexpr std::int32_t PLAYERS_VS_COMPUTER_RULE = 2;
constexpr std::int32_t PLAYERS_SURVIVE_RULE = 3;  // for conditions 1 and 3
constexpr std::uint32_t PERCENT = 100;
constexpr std::uint32_t TRAINING_NAME_OFFSET = 33;  // a training file's Name + 33 indexes the text tables
constexpr std::uint32_t TEXT_TABLE_SIZE = 49;
constexpr std::uint32_t COMBO_ENTRY_FIVE = 48;     // the fifth training event's title
constexpr std::int32_t LAST_TRAINING_PICTURE = 16;
constexpr std::int32_t LAST_MISSION_PICTURE = 33;
constexpr std::int32_t OLD_PICTURE_VERSION = 33;   // logic versions below use mission17/27.img
constexpr std::array<std::int32_t, 2> PICTURES_REPLACED_AT_33{17, 27};
constexpr std::uint16_t UNLIMITED_AMMO = 0xFFFF;
constexpr std::int32_t UNLIMITED_VALUE = -1;
constexpr std::uint8_t MISSION_ROPE_POWER = 4;
constexpr std::size_t ROPE_POWER_OFFSET = 0x85;    // body+0x85: weapon slot 24's power

// The [Options] keys the game reads, in its order, with their defaults;
// each stores the low byte.
struct OptionKey {
    std::string_view key;
    std::int32_t fallback = 0;
    SchemeOption option = SchemeOption::HOT_SEAT_DELAY;
};

constexpr std::array<OptionKey, 17> OPTION_KEYS{{
    {"FallDamage", 0, SchemeOption::FALL_DAMAGE},
    {"DisplayRoundTime", 0, SchemeOption::DISPLAY_ROUND_TIME},
    {"EnableActionReplay", 0, SchemeOption::AUTOMATIC_REPLAYS},
    {"LandRetreatTime", 3, SchemeOption::RETREAT_TIME},
    {"RopeRetreatTime", 5, SchemeOption::ROPE_RETREAT_TIME},
    {"RoundTime", 30, SchemeOption::ROUND_TIME},
    {"TurnTime", 45, SchemeOption::TURN_TIME},
    {"MineFuse", 3, SchemeOption::MINE_DELAY},
    {"ObjectType", 0, SchemeOption::HAZARDOUS_OBJECTS},
    {"WeaponCrateDrops", 0, SchemeOption::WEAPON_CRATE_PROBABILITY},
    {"HealthCrateDrops", 0, SchemeOption::HEALTH_CRATE_PROBABILITY},
    {"UtilityCrateDrops", 0, SchemeOption::UTILITY_CRATE_PROBABILITY},
    {"HealthCrateEnergy", 15, SchemeOption::HEALTH_CRATE_ENERGY},
    {"EnableSecretWeapons", 1, SchemeOption::SUPER_WEAPONS},
    {"SuddenDeathType", 0, SchemeOption::SUDDEN_DEATH},
    {"PauseBetweenTurns", 10, SchemeOption::HOT_SEAT_DELAY},
    {"WormSelect", 0, SchemeOption::WORM_SELECT},
}};

std::uint8_t low_byte(std::uint32_t value) { return static_cast<std::uint8_t>(value); }

std::uint16_t low_word(std::uint32_t value) { return static_cast<std::uint16_t>(value); }

std::int8_t signed_byte(std::uint32_t value) { return std::bit_cast<std::int8_t>(low_byte(value)); }

std::int16_t signed_word(std::uint32_t value) { return std::bit_cast<std::int16_t>(low_word(value)); }

std::int32_t signed_value(std::uint32_t value) { return std::bit_cast<std::int32_t>(value); }

ids::Weapon file_weapon(std::uint32_t number) {
    const auto table = mission_data::file_weapon_kinds();
    return number < table.size() ? table[number] : ids::Weapon::NONE;
}

// The text tables' index: a training file's Name + 33, unsigned.
std::uint32_t text_index(MissionKind kind, std::int32_t name) {
    const auto index = std::bit_cast<std::uint32_t>(name);
    return kind == MissionKind::TRAINING ? index + TRAINING_NAME_OFFSET : index;
}

template <std::size_t Size>
LanguageString from_table(std::span<const LanguageString, Size> table, std::uint32_t index) {
    return index < table.size() ? table[index] : table[0];
}

// A worm count as WA.exe checks it: the low byte, signed, 1..8.
bool valid_worm_count(std::int8_t count) { return count >= 1 && count <= MAX_TEAM_WORMS; }

// One read of the file, typed: each reader returns the UINT Windows gives.
class Reader {
public:
    explicit Reader(const Profile& profile) : profile_(profile) {}

    [[nodiscard]] std::uint32_t integer(std::string_view section, std::string_view key, std::int32_t fallback) const {
        return profile_.get_int(section, key, fallback);
    }

    [[nodiscard]] bool flag(std::string_view section, std::string_view key) const {
        return integer(section, key, 0) != 0;
    }

    // A key whose default is what the match setup left in the settings:
    // nothing when the key is missing or empty.
    [[nodiscard]] std::optional<std::uint32_t> setup_or(std::string_view section, std::string_view key) const {
        if (profile_.get_string(section, key, {}, PROFILE_INT_BUFFER).empty()) {
            return std::nullopt;
        }

        return integer(section, key, 0);
    }

    [[nodiscard]] std::string text(std::string_view section, std::string_view key, std::string_view fallback,
                                   std::uint32_t buffer) const {
        return profile_.get_string(section, key, fallback, buffer);
    }

    [[nodiscard]] bool has_key(std::string_view section, std::string_view key) const {
        return profile_.value(section, key).has_value();
    }

private:
    const Profile& profile_;
};

std::unexpected<MissionFailure> fail(MissionError error, std::int32_t cpu_team = 0, std::int32_t section = 0,
                                     std::int32_t value = 0) {
    return std::unexpected(
        MissionFailure{.error = error, .cpu_team = cpu_team, .section_number = section, .value = value});
}

// Every Ammo_ key and every Delay_ key; both lists end with Armageddon a
// second time.
TeamWeapons read_team_weapons(const Reader& reader, std::string_view section, std::uint8_t alliance) {
    TeamWeapons weapons{.alliance = alliance};

    for (const auto& key : mission_data::ammo_keys()) {
        const std::uint32_t value = reader.integer(section, std::format("Ammo_{}", key.name), 0);
        if (value != 0) {
            weapons.ammo.push_back(AmmoChange{.kind = key.kind, .value = signed_value(value)});
        }
    }

    for (const auto& key : mission_data::delay_keys()) {
        weapons.delays[ids::weapon_index(key.kind)] =
            low_word(reader.integer(section, std::format("Delay_{}", key.name), 0));
    }

    return weapons;
}

// The worm keys into the roster's worm record.
MissionWorm read_worm(const Reader& reader, std::string_view section, std::uint8_t number, bool cpu_team) {
    const auto key = [number](std::string_view name) { return std::format("Worm{}_{}", number, name); };
    MissionWorm worm;
    worm.energy = low_word(reader.integer(section, key("Energy"), DEFAULT_ENERGY));
    worm.disease_points = low_word(reader.integer(section, key("DeseasePoints"), 0));
    worm.artillery_mode = low_byte(reader.integer(section, key("ArtileryMode"), 0));
    worm.place_worm = low_byte(reader.integer(section, key("PlaceWorm"), 0));
    worm.x = signed_value(reader.integer(section, key("XPosition"), 0));
    worm.y = signed_value(reader.integer(section, key("YPosition"), 0));

    if (cpu_team) {
        worm.fixed_weapon = file_weapon(reader.integer(section, key("FixedWeapon"), 0));
        worm.action_radius = low_word(reader.integer(section, key("ActionRadius"), 0));
    }

    worm.vital = low_byte(reader.integer(section, key("Vital"), 0));

    // A CPU worm with a position is placed there; the human team's are not.
    if (cpu_team && (worm.x != 0 || worm.y != 0)) {
        worm.place_worm = 1;
    }

    return worm;
}

MissionOverrides read_overrides(const Reader& reader) {
    MissionOverrides overrides;
    overrides.fall_damage = low_byte(reader.integer("Options", "FallDamage", 0));
    overrides.water_rise_per_turn = low_byte(reader.integer("Options", "SuddenDeathWaterRise", 0));
    overrides.sudden_death_health_drop = low_word(reader.integer("Options", "SuddenDeathWormDamage", 0));
    overrides.girder_radius = low_word(reader.integer("Options", "GirderRadius", DEFAULT_GIRDER_RADIUS));
    overrides.fixed_wind = low_word(reader.integer("Enviroment", "FixedWind", 0));

    if (const auto wind = reader.setup_or("Enviroment", "Wind")) {
        overrides.wind = signed_byte(*wind);
    }

    if (const auto friction = reader.setup_or("Enviroment", "Friction")) {
        overrides.friction_percent = low_byte(*friction);
    }

    overrides.roof_without_border = low_byte(reader.integer("Enviroment", "IndestructableBorder", 0));
    overrides.indestructible_land = low_byte(reader.integer("Enviroment", "IndestructableLandscape", 0));
    overrides.random_seed = reader.setup_or("Enviroment", "LogicRandomSeed");
    overrides.first_alliance = low_byte(reader.integer("Enviroment", "AlliedGroupToGoFirst", 0));
    overrides.music = signed_value(reader.integer("Enviroment", "Sound", DEFAULT_MUSIC));
    const std::uint32_t condition = reader.integer("Mission", "WinningCondition", 0);
    overrides.winning_condition = condition < WINNING_CONDITION_COUNT ? signed_value(condition) : -1;
    overrides.shots_keep_turn = low_byte(reader.integer("Options", "WeaponsDontEndTurn", 0));
    overrides.hurt_keeps_turn = low_byte(reader.integer("Options", "LossOfControlDoesntEndTurn", 0));
    overrides.round_ends_with_turn = low_byte(reader.integer("Options", "TurnEndFinishesGame", 0));
    overrides.jet_pack_time_limit = low_byte(reader.integer("Options", "JetPackTimeLimit", DEFAULT_JET_PACK_TIME));
    overrides.sheep_heaven = low_byte(reader.integer("Options", "Sheep", 0));
    overrides.score = low_byte(reader.integer("Options", "Score", 0));
    overrides.timer_waits_for_worm = low_byte(reader.integer("Options", "PauseTimerWhileFiring", DEFAULT_TIMER_WAITS));
    return overrides;
}

CrateBonus read_bonus(const Reader& reader, std::string_view section, std::string_view prefix) {
    return {.points = signed_value(reader.integer(section, std::format("{}_Bonus_Points", prefix), 0)),
            .turn_extension = signed_value(reader.integer(section, std::format("{}_Bonus_TurnExtension", prefix), 0))};
}

std::int16_t read_position(const Reader& reader, std::string_view section, std::string_view prefix,
                           std::string_view axis) {
    return signed_word(reader.integer(section, std::format("{}_{}Position", prefix, axis), 0));
}

bool read_flag(const Reader& reader, std::string_view section, std::string_view prefix, std::string_view name) {
    return reader.flag(section, std::format("{}_{}", prefix, name));
}

// The keys of one queued entry; the same names in both queues.
QueuePayload read_payload(const Reader& reader, std::string_view section, EventCode code) {
    switch (code) {
    case EventCode::PLACE_MINE:
    case EventCode::PLACE_DRUM: {
        const std::string_view prefix = code == EventCode::PLACE_MINE ? "PlaceMine" : "PlaceDrum";
        return PlaceObject{.x = read_position(reader, section, prefix, "X"),
                           .y = read_position(reader, section, prefix, "Y"),
                           .on_ground = signed_value(reader.integer(section, std::format("{}_OnGround", prefix), 0))};
    }
    case EventCode::PLACE_WEAPON_CRATE:
        return PlaceWeaponCrate{
            .bonus = read_bonus(reader, section, "PlaceWeapon"),
            .x = read_position(reader, section, "PlaceWeapon", "X"),
            .y = read_position(reader, section, "PlaceWeapon", "Y"),
            .contents = file_weapon(reader.integer(section, "PlaceWeapon_Contents", DEFAULT_CRATE_CONTENTS)),
            .ammo = signed_value(reader.integer(section, "PlaceWeapon_Ammo", DEFAULT_CRATE_AMMO)),
            .on_ground = read_flag(reader, section, "PlaceWeapon", "OnGround"),
            .marked = read_flag(reader, section, "PlaceWeapon", "Marked"),
            .vital = read_flag(reader, section, "PlaceWeapon", "Vital")};
    case EventCode::PLACE_HEALTH_CRATE:
        return PlaceHealthCrate{.bonus = read_bonus(reader, section, "PlaceHealth"),
                                .x = read_position(reader, section, "PlaceHealth", "X"),
                                .y = read_position(reader, section, "PlaceHealth", "Y"),
                                .health = signed_value(reader.integer(section, "PlaceHealth_Health", DEFAULT_HEALTH)),
                                .on_ground = read_flag(reader, section, "PlaceHealth", "OnGround"),
                                .marked = read_flag(reader, section, "PlaceHealth", "Marked"),
                                .vital = read_flag(reader, section, "PlaceHealth", "Vital")};
    case EventCode::PLACE_TARGET: {
        const std::uint32_t type = reader.integer(section, "PlaceTarget_TargetType", 0);
        return PlaceTarget{.bonus = read_bonus(reader, section, "PlaceTarget"),
                           .x = read_position(reader, section, "PlaceTarget", "X"),
                           .y = read_position(reader, section, "PlaceTarget", "Y"),
                           .target_type = type < TARGET_TYPE_COUNT ? type : 0,
                           .fall_speed = signed_value(reader.integer(section, "PlaceTarget_FallSpeed", 0)),
                           .on_ground = read_flag(reader, section, "PlaceTarget", "OnGround"),
                           .marked = read_flag(reader, section, "PlaceTarget", "Marked"),
                           .vital = read_flag(reader, section, "PlaceTarget", "Vital")};
    }
    case EventCode::SHOW_TEXT:
        return ShowText{.text =
                            from_table(mission_data::event_texts(), reader.integer(section, "Text_String_Index", 0))};
    case EventCode::JUMP_TO_TURN:
        return JumpToTurn{.turn = signed_value(reader.integer(section, "SetEventTurn_TurnNumber", 0))};
    default:
        return std::monostate{};
    }
}

bool queued_as_event(EventCode code) {
    // The event queue's codes: 1..14 have a case.
    return code >= EventCode::PLACE_MINE && code <= EventCode::JUMP_TO_TURN;
}

bool queued_as_sequence_step(EventCode code) {
    // The sequence's codes: 1..7 and 15..17 have a case.
    return (code >= EventCode::PLACE_MINE && code <= EventCode::SHOW_TEXT) ||
           (code >= EventCode::UNKNOWN_15 && code <= EventCode::RESTART_SEQUENCE);
}

enum class QueueKind : std::uint8_t {
    EVENTS,
    SEQUENCE,
};

// One of the two queues.
std::expected<std::vector<QueueEntry>, MissionFailure> read_queue(const Reader& reader, QueueKind kind,
                                                                  std::int32_t failed_attempts) {
    const bool events = kind == QueueKind::EVENTS;
    const auto section_name = [events](std::int32_t number) {
        return std::format("{}{:04}", events ? "Event" : "Sequence", number);
    };
    std::vector<QueueEntry> queue;

    // The first section's EventEnd is read before the walk: when it is set,
    // there is no queue at all, not even that section's entry.
    if (reader.flag(section_name(1), "EventEnd")) {
        return queue;
    }

    for (std::int32_t number = 1; number <= MAX_QUEUE_SECTION; ++number) {
        const std::string section = section_name(number);
        const std::int32_t retries = signed_value(reader.integer(section, "Retries", 0));

        // Absent sections pass this test too, so once the queue is full any
        // later section number before EventEnd fails.
        if (retries <= failed_attempts) {
            if (queue.size() >= MAX_QUEUE_ENTRIES) {
                return fail(events ? MissionError::TOO_MANY_EVENTS : MissionError::TOO_MANY_SEQUENCE_STEPS, 0, number);
            }

            QueueEntry entry{.section_number = number, .retries = retries};

            if (events) {
                entry.turn = signed_value(reader.integer(section, "Turn", 0));
            }

            entry.type_of_event = reader.integer(section, "TypeOfEvent", 0);
            entry.code = event_code(entry.type_of_event);

            if (events ? queued_as_event(entry.code) : queued_as_sequence_step(entry.code)) {
                entry.payload = read_payload(reader, section, entry.code);
                queue.push_back(entry);
            }
        }

        if (reader.flag(section, "EventEnd")) {
            break;
        }
    }

    return queue;
}

// One CPU team's lobby keys.
std::expected<CpuTeam, MissionFailure> read_cpu_team(const Reader& reader, std::int32_t number) {
    const std::string section = std::format("CPUTeam{}", number);
    CpuTeam team;
    const std::uint32_t skill = reader.integer(section, "TeamSkill", DEFAULT_SKILL);
    if (skill > MAX_SKILL) {
        return fail(MissionError::INVALID_SKILL, number, 0, signed_value(skill));
    }

    team.skill = low_byte(skill);
    team.alliance = low_byte(reader.integer(section, "AlliedGroup", DEFAULT_ALLIANCE));

    if (team.alliance >= MISSION_ALLIANCE_COUNT) {
        return fail(MissionError::INVALID_ALLIANCE, number, 0, team.alliance);
    }

    if (reader.has_key(section, "SoundBank")) {
        team.sound_bank = reader.text(section, "SoundBank", {}, SOUND_BANK_BUFFER);
    }

    const std::int8_t worms = signed_byte(reader.integer(section, "NumberOfWorms", DEFAULT_WORM_COUNT));
    if (!valid_worm_count(worms)) {
        return fail(MissionError::INVALID_WORM_COUNT, number, 0, worms);
    }

    team.worm_count = static_cast<std::uint8_t>(worms);
    team.mission_vital = reader.flag(section, "MissionVital");
    team.name = from_table(mission_data::team_names(), reader.integer(section, "TeamNameNumber", 0));

    for (std::uint8_t worm = 1; worm <= team.worm_count; ++worm) {
        team.worm_names.push_back(
            from_table(mission_data::worm_names(), reader.integer(section, std::format("Worm{}_NameNumber", worm), 0)));
    }

    return team;
}

}  // namespace

std::optional<LanguageString> mission_error_message(MissionError error) {
    switch (error) {
    case MissionError::NUMBER_MISSING:
        return LanguageString::MISSION_NUMBER_MISMATCH;
    case MissionError::NOT_ENOUGH_TEAMS:
        return LanguageString::MISSION_NOT_ENOUGH_TEAMS;
    case MissionError::TOO_MANY_TEAMS:
        return LanguageString::MISSION_TOO_MANY_TEAMS;
    case MissionError::BAD_HUMAN_WORM_COUNT:
        return LanguageString::MISSION_BAD_HUMAN_WORMCOUNT;
    case MissionError::INVALID_SKILL:
        return LanguageString::MISSION_INVALID_SKILL;
    case MissionError::INVALID_ALLIANCE:
        return LanguageString::MISSION_INVALID_COLOUR;
    case MissionError::INVALID_WORM_COUNT:
        return LanguageString::MISSION_INVALID_WORMCOUNT;
    case MissionError::TOO_MANY_EVENTS:
        return LanguageString::MISSION_TOO_MANY_TURN_EVENTS;
    case MissionError::TOO_MANY_SEQUENCE_STEPS:
        return LanguageString::MISSION_TOO_MANY_SEQ_EVENTS;
    case MissionError::NO_LAND:
        return LanguageString::MISSION_NO_LAND;
    default:  // MissionError::UTF16_TEXT
        return std::nullopt;
    }
}

EventCode event_code(std::uint32_t type_of_event) {
    const auto table = mission_data::event_codes();
    return type_of_event < table.size() ? table[type_of_event] : EventCode::NONE;
}

std::uint16_t apply_ammo(std::uint16_t slot, std::int32_t value) {
    if (slot == UNLIMITED_AMMO || value == 0) {
        return slot;
    }

    if (value == UNLIMITED_VALUE) {
        return UNLIMITED_AMMO;
    }

    return static_cast<std::uint16_t>(slot + value);
}

void apply_team_weapons(const TeamWeapons& weapons, std::span<std::uint16_t, ids::WEAPON_COUNT> ammo,
                        std::span<std::uint16_t, ids::WEAPON_COUNT> delays) {
    for (const AmmoChange& change : weapons.ammo) {
        std::uint16_t& slot = ammo[ids::weapon_index(change.kind)];
        slot = apply_ammo(slot, change.value);
    }

    for (const auto& key : mission_data::delay_keys()) {
        delays[ids::weapon_index(key.kind)] = weapons.delays[ids::weapon_index(key.kind)];
    }
}

std::int32_t MissionOverrides::win_rule() const {
    return winning_condition == 1 || winning_condition == 3 ? PLAYERS_SURVIVE_RULE : PLAYERS_VS_COMPUTER_RULE;
}

std::optional<std::uint32_t> MissionOverrides::entity_friction() const {
    if (!friction_percent) {
        return std::nullopt;
    }

    return (std::uint32_t{*friction_percent} << 16) / PERCENT;
}

std::expected<MissionFile, MissionFailure> read_mission(std::span<const std::uint8_t> file,
                                                        const MissionReadOptions& options) {
    const auto profile = Profile::parse(file);
    if (!profile) {
        return fail(MissionError::UTF16_TEXT);
    }

    return read_mission(*profile, options);
}

std::expected<MissionFile, MissionFailure> read_mission(const Profile& profile, const MissionReadOptions& options) {
    const Reader reader(profile);
    MissionFile mission;

    // Only compared with -1; the number is not used.
    const std::uint32_t number = reader.integer("Mission", "MissionNumber", DEFAULT_MISSION_NUMBER);
    if (signed_value(number) == DEFAULT_MISSION_NUMBER) {
        return fail(MissionError::NUMBER_MISSING, 0, 0, -1);
    }

    mission.teams_in_mission = signed_value(reader.integer("Teams", "TeamsInMission", DEFAULT_TEAMS));

    if (mission.teams_in_mission < 2) {
        // WinningCondition is read twice, for 0 and for 2.
        const std::uint32_t condition = reader.integer("Mission", "WinningCondition", 0);
        if (condition == 0 || condition == 2) {
            return fail(MissionError::NOT_ENOUGH_TEAMS, 0, 0, mission.teams_in_mission);
        }
    }

    if (mission.teams_in_mission > MAX_MISSION_TEAMS) {
        return fail(MissionError::TOO_MANY_TEAMS, 0, 0, mission.teams_in_mission);
    }

    // The [Options] keys over the mission scheme.
    for (const OptionKey& key : OPTION_KEYS) {
        mission.scheme_options.push_back(
            {.option = key.option, .value = low_byte(reader.integer("Options", key.key, key.fallback))});
    }

    const std::int8_t human_worms = signed_byte(reader.integer("HumanTeam", "NumberOfWorms", DEFAULT_WORM_COUNT));
    if (!valid_worm_count(human_worms)) {
        return fail(MissionError::BAD_HUMAN_WORM_COUNT, 0, 0, human_worms);
    }

    mission.human_worm_count = static_cast<std::uint8_t>(human_worms);

    for (std::int32_t team = 1; team < mission.teams_in_mission; ++team) {
        auto cpu_team = read_cpu_team(reader, team);
        if (!cpu_team) {
            return std::unexpected(cpu_team.error());
        }

        mission.cpu_teams.push_back(std::move(*cpu_team));
    }

    mission.overrides = read_overrides(reader);
    auto events = read_queue(reader, QueueKind::EVENTS, options.failed_attempts);
    if (!events) {
        return std::unexpected(events.error());
    }

    mission.events = std::move(*events);
    auto sequence = read_queue(reader, QueueKind::SEQUENCE, options.failed_attempts);
    if (!sequence) {
        return std::unexpected(sequence.error());
    }

    mission.sequence = std::move(*sequence);

    // An exact, case-sensitive compare: "None" passes.
    mission.land_file = reader.text("Enviroment", "LandFile", NO_LAND, LAND_FILE_BUFFER);

    if (mission.land_file == NO_LAND) {
        return fail(MissionError::NO_LAND);
    }

    mission.human_weapons = read_team_weapons(reader, "HumanTeam", 0);
    mission.training_removes_skip_and_surrender = options.kind == MissionKind::TRAINING;

    for (std::uint8_t worm = 1; worm <= mission.human_worm_count; ++worm) {
        mission.human_worms.push_back(read_worm(reader, "HumanTeam", worm, false));
    }

    for (std::size_t index = 0; index < mission.cpu_teams.size(); ++index) {
        CpuTeam& team = mission.cpu_teams[index];
        const std::string section = std::format("CPUTeam{}", index + 1);
        team.weapons = read_team_weapons(reader, section, team.alliance);

        for (std::uint8_t worm = 1; worm <= team.worm_count; ++worm) {
            team.worms.push_back(read_worm(reader, section, worm, true));
        }
    }

    mission.description_name = description_name(profile);
    return mission;
}

SchemeBody mission_scheme(const BuiltinSchemes& builtins, const MissionFile& file) {
    SchemeBody body = builtins.load(MISSION_SCHEME_INDEX);

    for (const SchemeOptionValue& value : file.scheme_options) {
        body.bytes[std::to_underlying(value.option)] = value.value;
    }

    body.bytes[ROPE_POWER_OFFSET] = MISSION_ROPE_POWER;
    return body;
}

std::string mission_file_path(std::string_view data_folder, MissionKind kind, std::int32_t number) {
    return std::format("{}\\Mission\\{}{}.wam", data_folder, kind == MissionKind::MISSION ? "mission" : "training",
                       number);
}

std::int32_t description_name(const Profile& profile) {
    return std::bit_cast<std::int32_t>(profile.get_int("Description", "Name", 0));
}

LanguageString mission_title(MissionKind kind, std::int32_t name, bool data_in_game_folder) {
    const std::uint32_t index = text_index(kind, name);
    if (index == COMBO_ENTRY_FIVE) {
        return data_in_game_folder ? LanguageString::TRAINING_COMBO_ENTRIES_5_STEAM
                                   : LanguageString::TRAINING_COMBO_ENTRIES_5_CD;
    }

    return index < TEXT_TABLE_SIZE ? mission_data::titles()[index] : LanguageString::MISSION_NO_MISSION;
}

LanguageString mission_briefing(MissionKind kind, std::int32_t name) {
    const std::uint32_t index = text_index(kind, name);
    return index < TEXT_TABLE_SIZE ? mission_data::details()[index] : LanguageString::MISSION_NO_MISSION;
}

std::string mission_thumbnail_path(MissionKind kind, std::int32_t name) {
    return std::format("graphics\\missionmenu\\thumb{}.bmp", kind == MissionKind::MISSION ? name : 0);
}

// The map descriptor's picture.
MissionPicture mission_picture(MissionKind kind, std::int32_t name, std::int32_t logic_version,
                               bool old_picture_exists) {
    // A training file's picture is -Name, negated unsigned.
    const std::int32_t number =
        kind == MissionKind::MISSION ? name : std::bit_cast<std::int32_t>(0U - std::bit_cast<std::uint32_t>(name));
    if (number >= -LAST_TRAINING_PICTURE && number <= -1) {
        const std::string_view image = mission_data::training_images()[static_cast<std::size_t>(-number)];
        if (!image.empty()) {
            return {.source = MissionPictureSource::IMAGE, .image = image};
        }

        return {.source = MissionPictureSource::TRAINING_FOLDER, .number = -number};
    }

    if (number >= 1 && number <= LAST_MISSION_PICTURE) {
        const bool replaced = std::ranges::find(PICTURES_REPLACED_AT_33, number) != PICTURES_REPLACED_AT_33.end();
        const std::string_view image = mission_data::mission_images()[static_cast<std::size_t>(number)];
        if ((replaced && logic_version < OLD_PICTURE_VERSION && old_picture_exists) || image.empty()) {
            return {.source = MissionPictureSource::MISSION_FOLDER, .number = number};
        }

        return {.source = MissionPictureSource::IMAGE, .image = image};
    }

    return {};
}

std::string mission_picture_path(std::string_view data_folder, const MissionPicture& picture) {
    switch (picture.source) {
    case MissionPictureSource::IMAGE:
        return std::format("{}\\Image\\{}.img", data_folder, picture.image);
    case MissionPictureSource::MISSION_FOLDER:
        return std::format("{}\\Mission\\mission{}.img", data_folder, picture.number);
    case MissionPictureSource::TRAINING_FOLDER:
        return std::format("{}\\Mission\\training{}.img", data_folder, picture.number);
    default:  // MissionPictureSource::NONE
        return {};
    }
}

std::string event_text(std::string_view text) { return std::string(text.substr(0, EVENT_TEXT_LIMIT)); }

std::vector<QueueEntry> drop_long_sequence_texts(std::span<const QueueEntry> sequence,
                                                 const std::function<std::string_view(LanguageString)>& text) {
    std::vector<QueueEntry> kept;

    for (const QueueEntry& entry : sequence) {
        const auto* const show = std::get_if<ShowText>(&entry.payload);
        if (show != nullptr && text(show->text).size() >= SEQUENCE_TEXT_LIMIT) {
            continue;
        }

        kept.push_back(entry);
    }

    return kept;
}

}  // namespace wh::assets
