// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::mission -- WA.exe 3.8.1's single-player files,
// DATA\Mission\mission<N>.wam (N 0..32, the mission screen's slot) and
// training<N>.wam (1..9 the basic lessons, 11..16 the training events), as
// the game reads them.
//
// A .wam file is a Windows profile file read key by key through
// GetPrivateProfileIntA/StringA (profile.hh), so it has no grammar of its own:
// what matters is which keys WA.exe asks for, in which order, with which
// defaults, how wide it stores them and what it checks. The sections it
// reads: [Mission], [Teams], [Options], [HumanTeam], [CPUTeam1]..[CPUTeam5],
// [Enviroment] (sic), [Event0001]..[Event0300], [Sequence0001]..
// [Sequence0300] and [Description].
//
// What the file sets, and where WA.exe puts it:
//   - [Options] keys over built-in scheme 4 (mission_scheme);
//   - teams into the lobby team records and the roster: the human team's
//     worm count, each CPU team's skill, alliance, speech bank, worm count,
//     name and worms; weapons per team, ADDED to its alliance's stock;
//   - match settings (wind, friction, seed, sudden death, turn rules, the
//     winning condition): MissionOverrides;
//   - two script queues: events (by turn) and sequence steps (wh-sim's event
//     and setup queues), filtered by the team's failed attempts;
//   - [Description] Name: the mission's identity, which picks its title,
//     briefing, thumbnail and map picture (the file number does not).
// Texts are language strings (LanguageString), not in the file.
#pragma once

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/program/profile.hh>
#include <wh/assets/text/language_ids.hh>
#include <wh/ids/weapon.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace wh::assets {

inline constexpr std::int32_t MAX_MISSION_TEAMS = 6;  // the human team and five CPU teams
inline constexpr std::uint8_t MAX_TEAM_WORMS = 8;
inline constexpr std::uint8_t MISSION_ALLIANCE_COUNT = 6;
inline constexpr std::size_t MAX_QUEUE_ENTRIES = 128;
inline constexpr std::int32_t MAX_QUEUE_SECTION = 300;  // [Event0300], [Sequence0300]
inline constexpr std::int32_t TRAINING_ATTEMPTS = 999999;  // a training event's failed attempts
inline constexpr std::size_t EVENT_TEXT_LIMIT = 127;       // events keep this much of a text
inline constexpr std::size_t SEQUENCE_TEXT_LIMIT = 128;    // sequence steps with a text this long are dropped
inline constexpr std::size_t TEAM_NAME_LIMIT = 16;         // the lobby's 17-byte name fields
inline constexpr std::uint32_t SOUND_BANK_BUFFER = 65;
inline constexpr std::uint32_t LAND_FILE_BUFFER = 48;
inline constexpr std::int32_t MISSION_SCHEME_INDEX = 4;    // built-in scheme 4, resource 285

enum class MissionKind : std::uint8_t {
    MISSION,
    TRAINING,
};

// WA.exe's failures, in the order it checks them; each shows a message.
enum class MissionError : std::uint8_t {
    UTF16_TEXT,               // Windows would read the file as UTF-16
    NUMBER_MISSING,           // [Mission] MissionNumber absent or -1
    NOT_ENOUGH_TEAMS,         // TeamsInMission under 2 with WinningCondition 0 or 2
    TOO_MANY_TEAMS,           // TeamsInMission over 6
    BAD_HUMAN_WORM_COUNT,     // [HumanTeam] NumberOfWorms' low byte not 1..8
    INVALID_SKILL,            // a CPU team's TeamSkill over 100 (unsigned)
    INVALID_ALLIANCE,         // a CPU team's AlliedGroup low byte 6 or more
    INVALID_WORM_COUNT,       // a CPU team's NumberOfWorms' low byte not 1..8
    TOO_MANY_EVENTS,          // a 129th event would be queued
    TOO_MANY_SEQUENCE_STEPS,  // a 129th sequence step would be queued
    NO_LAND,                  // [Enviroment] LandFile absent or exactly "none"
};

// The message WA.exe shows (MISSION_NUMBER_MISMATCH .. MISSION_TOO_MANY_SEQ_EVENTS).
[[nodiscard]] std::optional<LanguageString> mission_error_message(MissionError error);

struct MissionFailure {
    MissionError error = MissionError::UTF16_TEXT;
    std::int32_t cpu_team = 0;        // 1..5 for the CPU team checks
    std::int32_t section_number = 0;  // the section a queue was full at
    std::int32_t value = 0;           // the value as WA.exe tested it
};

// The command a queued entry runs (TypeOfEvent through WA.exe's own
// table). 1..7 are placed or shown as the match spawns its entries, 8..14
// run from the event queue, 15..18 from the sequence. Names for 8..11, 15
// and 16 say only where they come from; their effect is not decoded.
enum class EventCode : std::uint8_t {
    NONE = 0,
    PLACE_MINE = 1,
    PLACE_DRUM = 2,
    PLACE_WEAPON_CRATE = 3,
    PLACE_HEALTH_CRATE = 4,
    PLACE_TARGET = 5,
    END_ROUND = 6,
    SHOW_TEXT = 7,
    UNKNOWN_8 = 8,
    UNKNOWN_9 = 9,
    UNKNOWN_10 = 10,
    UNKNOWN_11 = 11,
    SET_FLAG = 12,
    CLEAR_FLAG = 13,
    JUMP_TO_TURN = 14,
    UNKNOWN_15 = 15,
    UNKNOWN_16 = 16,
    RESTART_SEQUENCE = 17,
    WAIT_TURN = 18,  // no TypeOfEvent gives it
    UNKNOWN_19 = 19,
};

// What TypeOfEvent becomes; none for values 19 and up (unsigned).
[[nodiscard]] EventCode event_code(std::uint32_t type_of_event);

// PlaceMine_* / PlaceDrum_*.
struct PlaceObject {
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::int32_t on_ground = 0;  // raw: handed to the constructor as it is
};

struct CrateBonus {
    std::int32_t points = 0;          // *_Bonus_Points
    std::int32_t turn_extension = 0;  // *_Bonus_TurnExtension
};

// PlaceWeapon_*. A negative x asks for a random spawn point.
struct PlaceWeaponCrate {
    CrateBonus bonus{};
    std::int16_t x = 0;
    std::int16_t y = 0;
    ids::Weapon contents = ids::Weapon::BAZOOKA;  // from the file's weapon number; NONE past 68
    std::int32_t ammo = 1;
    bool on_ground = false;
    bool marked = false;
    bool vital = false;
};

// PlaceHealth_*.
struct PlaceHealthCrate {
    CrateBonus bonus{};
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::int32_t health = 15;
    bool on_ground = false;
    bool marked = false;
    bool vital = false;
};

// PlaceTarget_*.
struct PlaceTarget {
    CrateBonus bonus{};
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::uint32_t target_type = 0;  // 0 or 1; anything else becomes 0
    std::int32_t fall_speed = 0;
    bool on_ground = false;
    bool marked = false;
    bool vital = false;
};

// Text_String_Index: EVENTTEXT_0..116, EVENTTEXT_0 out of range.
struct ShowText {
    LanguageString text = LanguageString::EVENTTEXT_0;
};

// The SetEventTurn_TurnNumber key.
struct JumpToTurn {
    std::int32_t turn = 0;
};

using QueuePayload =
    std::variant<std::monostate, PlaceObject, PlaceWeaponCrate, PlaceHealthCrate, PlaceTarget, ShowText, JumpToTurn>;

struct QueueEntry {
    std::int32_t section_number = 0;  // NNNN of [EventNNNN] / [SequenceNNNN]
    std::int32_t retries = 0;         // queued from this many failed attempts on
    std::int32_t turn = 0;            // events only
    std::uint32_t type_of_event = 0;
    EventCode code = EventCode::NONE;
    QueuePayload payload{};
};

struct MissionWorm {
    std::uint16_t energy = 100;
    std::uint16_t disease_points = 0;  // poison (Worm%d_DeseasePoints)
    std::uint8_t artillery_mode = 0;
    std::uint8_t place_worm = 0;  // CPU worms with a position get 1
    std::int32_t x = 0;
    std::int32_t y = 0;
    ids::Weapon fixed_weapon = ids::Weapon::NONE;  // CPU worms only
    std::uint16_t action_radius = 0;             // CPU worms only
    std::uint8_t vital = 0;
};

// One team's Ammo_ and Delay_ keys.
struct AmmoChange {
    ids::Weapon kind = ids::Weapon::NONE;
    std::int32_t value = 0;  // -1: unlimited; else added (16-bit)
};

struct TeamWeapons {
    std::uint8_t alliance = 0;
    std::vector<AmmoChange> ammo{};  // in WA.exe's order, zero values left out; Armageddon twice
    // The delay of every kind WA.exe writes (a missing key writes 0); kinds
    // 0, SKIP_GO and SURRENDER are not written.
    std::array<std::uint16_t, ids::WEAPON_COUNT> delays{};
};

// One u16 ammo slot after an Ammo_ key: unlimited (0xFFFF) stays, 0 changes
// nothing, -1 makes it unlimited, anything else is added.
[[nodiscard]] std::uint16_t apply_ammo(std::uint16_t slot, std::int32_t value);
// Applies a team's keys to its alliance's slots, as WA.exe does after the
// built-in scheme set them up; delays are written whole.
void apply_team_weapons(const TeamWeapons& weapons, std::span<std::uint16_t, ids::WEAPON_COUNT> ammo,
                        std::span<std::uint16_t, ids::WEAPON_COUNT> delays);

struct CpuTeam {
    std::uint8_t skill = 50;  // the lobby's player byte is -skill
    std::uint8_t alliance = 1;
    std::optional<std::string> sound_bank{};  // none: the language's own bank
    std::uint8_t worm_count = 1;
    bool mission_vital = false;  // its alliance loses with it
    LanguageString name = LanguageString::TEAMNAME0;
    std::vector<LanguageString> worm_names{};
    TeamWeapons weapons{};
    std::vector<MissionWorm> worms{};
};

// The match settings the file writes straight in.
struct MissionOverrides {
    std::uint8_t fall_damage = 0;
    std::uint8_t water_rise_per_turn = 0;
    std::uint16_t sudden_death_health_drop = 0;
    std::uint16_t girder_radius = 400;
    // Wind: none keeps the setup's; negative fixes it at FixedWind, else
    // it is the maximum wind.
    std::optional<std::int8_t> wind{};
    std::uint16_t fixed_wind = 0;
    std::optional<std::uint8_t> friction_percent{};  // none keeps the setup's
    std::uint8_t roof_without_border = 0;            // IndestructableBorder
    std::uint8_t indestructible_land = 0;
    std::optional<std::uint32_t> random_seed{};      // none keeps the setup's
    std::uint8_t first_alliance = 0;
    std::int32_t music = -1;  // 0 no music, -1 random tracks, else the first track
    std::int32_t winning_condition = 0;  // 0..3, or -1 for anything else
    std::uint8_t shots_keep_turn = 0;
    std::uint8_t hurt_keeps_turn = 0;
    std::uint8_t round_ends_with_turn = 0;
    std::uint8_t jet_pack_time_limit = 20;
    std::uint8_t sheep_heaven = 0;
    std::uint8_t score = 0;
    std::uint8_t timer_waits_for_worm = 1;

    // The match's win rule: 3, the players surviving, for
    // conditions 1 and 3, else 2, the players against the computer.
    [[nodiscard]] std::int32_t win_rule() const;
    // The entity friction the setup derives from the percentage.
    [[nodiscard]] std::optional<std::uint32_t> entity_friction() const;
};

struct SchemeOptionValue {
    SchemeOption option = SchemeOption::HOT_SEAT_DELAY;
    std::uint8_t value = 0;
};

struct MissionFile {
    std::int32_t teams_in_mission = 1;
    // [Options] over built-in scheme 4, in WA.exe's order, as stored bytes.
    std::vector<SchemeOptionValue> scheme_options{};
    std::uint8_t human_worm_count = 1;
    TeamWeapons human_weapons{};
    std::vector<MissionWorm> human_worms{};
    std::vector<CpuTeam> cpu_teams{};
    MissionOverrides overrides{};
    std::vector<QueueEntry> events{};     // queued for the given failed attempts
    std::vector<QueueEntry> sequence{};
    std::string land_file{};
    bool training_removes_skip_and_surrender = false;
    std::int32_t description_name = 0;  // [Description] Name
};

struct MissionReadOptions {
    MissionKind kind = MissionKind::MISSION;
    // The team's failed attempts at this mission (0..127 in WG.WGT);
    // training uses training_attempts.
    std::int32_t failed_attempts = 0;
};

// A mission file read whole.
[[nodiscard]] std::expected<MissionFile, MissionFailure> read_mission(std::span<const std::uint8_t> file,
                                                                      const MissionReadOptions& options = {});
[[nodiscard]] std::expected<MissionFile, MissionFailure> read_mission(const Profile& profile,
                                                                      const MissionReadOptions& options = {});

// The missions' built-in scheme of `builtins` with the file's options, Ninja
// Rope's power set to 4.
[[nodiscard]] SchemeBody mission_scheme(const BuiltinSchemes& builtins, const MissionFile& file);

// "mission%d.wam" / "training%d.wam", in the data folder's Mission folder.
[[nodiscard]] std::string mission_file_path(std::string_view data_folder, MissionKind kind, std::int32_t number);

// [Description] Name as the front end reads it.
[[nodiscard]] std::int32_t description_name(const Profile& profile);

// The texts and pictures [Description] Name picks: the title, the detail,
// the thumbnail and the map picture. The fifth training event's title names
// the CD or the game folder.
[[nodiscard]] LanguageString mission_title(MissionKind kind, std::int32_t name, bool data_in_game_folder);
[[nodiscard]] LanguageString mission_briefing(MissionKind kind, std::int32_t name);
[[nodiscard]] std::string mission_thumbnail_path(MissionKind kind, std::int32_t name);

enum class MissionPictureSource : std::uint8_t {
    NONE,
    IMAGE,             // <data>\Image\<image>.img
    MISSION_FOLDER,    // <data>\Mission\mission<number>.img
    TRAINING_FOLDER,   // <data>\Mission\training<number>.img
};

struct MissionPicture {
    MissionPictureSource source = MissionPictureSource::NONE;
    std::string_view image{};
    std::int32_t number = 0;
};

// The map picture. Missions 17 and 27 used their own pictures before logic
// version 33; replays of that age still do when the file exists.
[[nodiscard]] MissionPicture mission_picture(MissionKind kind, std::int32_t name, std::int32_t logic_version,
                                             bool old_picture_exists);
[[nodiscard]] std::string mission_picture_path(std::string_view data_folder, const MissionPicture& picture);

// What WA.exe does with a SHOW_TEXT entry's string once the language is
// known: events keep 127 characters, sequence steps of 128 or more are
// dropped. Returns the sequence without them; `text` gives each string.
[[nodiscard]] std::string event_text(std::string_view text);
[[nodiscard]] std::vector<QueueEntry> drop_long_sequence_texts(
    std::span<const QueueEntry> sequence, const std::function<std::string_view(LanguageString)>& text);

}  // namespace wh::assets
