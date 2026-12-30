// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wagame -- the whole header chunk of a .WAgame replay, as
// WA.exe reads it to play the file.
//
// After the prefix (summarize, wagame.hh) the chunk holds, in order:
//   kind 1, a match set up in the front end: the scheme, the match seed, two
//     option defaults, the local player's name and slot and 13 player slots;
//   kinds 2 and 3, a mission (3 when the mission's WinningCondition is 1 or
//     3): its winning condition;
//   every kind: the build stamp and the 6 team slots;
//   kind 1: the alliance setup; missions: the seed, the player names and the
//     mission state (the roster, alliances, the event queues and an image of
//     the expanded settings).
// Bytes after the last field are allowed: the game ignores them, and a
// mission's reserved block (mission_reserved_size) is skipped unread.
//
// The layout follows the header format, the logic version, scheme bytes 8
// (stockpiling) and 9 (worm select) and the number of teams and alliances,
// never the container format, which only has to be one this code reads (2 to
// 20). Every field is kept as WA.exe reads it, so write_header gives the chunk
// back byte for byte. A field whose use is not known yet is named unknown_<n>.
// Each field has the width WA.exe reads. It is signed where the game uses it
// signed, as the comment beside it says; an unsigned field says only that no
// signed use is known yet. The scheme stays its raw bytes (wh::assets decodes
// schemes).
//
// WA.exe read every replay of both replay folders and every vector of
// tests/protocol/dataset/wagame_header_vectors.txt, and its result and the
// match it set up were compared with parse_header.
#pragma once

#include <wh/protocol/wagame.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace wh::protocol::wagame {

// A counted string as WA.exe reads it: a u8 length, at most Max, then that
// many bytes. They are kept exactly, a NUL included; WA.exe copies them into a
// Max + 1 byte field and ends them with a NUL. WA.exe writes the length up to
// the first NUL when it records, so its own strings hold none.
template <std::size_t Max>
struct CountedString {
    std::vector<std::uint8_t> bytes;

    friend bool operator==(const CountedString&, const CountedString&) = default;
};

// A team or worm name: 17 raw bytes below logic version 10, a counted string
// of at most 16 from 10 on.
using RawName = std::array<std::uint8_t, 17>;
using Name = std::variant<RawName, CountedString<16>>;

// ---------------------------------------------------------------- kind 1

// The byte after "SCHM": how many scheme bytes follow.
enum class SchemeVersion : std::uint8_t {
    V1 = 1,  // 0xD8 bytes: the options and 45 weapons
    V2 = 2,  // 0x124 bytes: and the 19 super weapons
    V3 = 3,  // 0x124 bytes and 1 to 0x6E extended-option bytes; header format 20 only
};

struct SchemeBlock {
    // From header format 3, tested signed: 0 or more loads that built-in
    // scheme under the bytes below. Below format 3 WA.exe keeps whatever
    // scheme it held. The byte is the low byte of the game's scheme number: a
    // negative byte keeps the upper bytes the number held before, which the
    // setup cannot tell apart, since the match setup takes only 1 to 17 as
    // built-in.
    std::optional<std::int8_t> builtin;
    SchemeVersion version = SchemeVersion::V1;
    // The bytes after the version: the scheme the match plays. Header format
    // 20 puts a u32 length before "SCHM", always data.size() + 5, so it is not
    // kept.
    std::vector<std::uint8_t> data;

    friend bool operator==(const SchemeBlock&, const SchemeBlock&) = default;
};

// One of the 13 player slots.
struct PlayerSlot {
    std::uint8_t marker = 1;  // any value but 0 (WA.exe writes 1)
    CountedString<16> name;
    // A binary record of the player's client (build numbers and a country
    // code): the version blob of wh/protocol/lobby/version_info.hh.
    CountedString<48> client_info;
    CountedString<40> league;
    std::int16_t machine = 0;  // the front end reads it signed
    std::uint8_t team_count = 0;
    // Minus 2, picks a default speech bank by country for a team of this
    // player's whose bank is missing.
    std::uint32_t speech_country = 0;
    std::int8_t flames = 0;  // signed; copied to the player's roster entry in some games

    friend bool operator==(const PlayerSlot&, const PlayerSlot&) = default;
};

// An alliance's weapons carried over by stockpiling (scheme byte 8 not 0).
struct StockedWeapons {
    std::uint8_t marker = 0;                                // any value but 0 has a row
    std::optional<std::array<std::uint8_t, 0x8E>> weapons;  // when the marker is not 0

    friend bool operator==(const StockedWeapons&, const StockedWeapons&) = default;
};

struct AllianceEntry {
    // 0 .. teams - 1; the turn order reads it signed.
    std::int8_t first_team = 0;
    std::optional<StockedWeapons> stock;  // when scheme byte 8 is not 0

    friend bool operator==(const AllianceEntry&, const AllianceEntry&) = default;
};

// The recorded turn order.
struct AllianceOrder {
    std::int8_t lead = 0;  // 0 .. alliances - 1; the turn order reads it signed
    // One per alliance in use, in order of first appearance among the present
    // teams (the match setup numbers them so).
    std::vector<AllianceEntry> alliances;
    // From header format 12, for logic versions -1 to 1, when scheme byte 9 is
    // not 0: 0 or 1 over the worm-select mode the scheme expansion set.
    std::optional<std::uint8_t> worm_select;

    friend bool operator==(const AllianceOrder&, const AllianceOrder&) = default;
};

struct AllianceSetup {
    // How many games of this match were played before this one. The match
    // setup counts the loaded game in, so WA.exe holds the value plus 1 after
    // the load, and the community's consecutive rounds of one match hold 0, 1,
    // 2, ... 0: WA.exe draws the lead alliance and each alliance's first team
    // from the seed and reads nothing more. Any other value: the order carried
    // from the earlier games follows; 0xFFFF draws first and then reads the
    // order over the draw.
    std::uint16_t earlier_games = 0;
    std::optional<AllianceOrder> order;  // when earlier_games is not 0

    friend bool operator==(const AllianceSetup&, const AllianceSetup&) = default;
};

// Header kind 1.
struct MatchSetup {
    SchemeBlock scheme;
    // The match seed. For earlier_games 0 and 0xFFFF the alliance draw rolls
    // it once per pick first; then the match takes it as its seed and the
    // setup's own copy is rolled once more.
    std::uint32_t seed = 0;
    // The scheme expansion uses 25 times the first for the blood level and 20
    // times the second for the rope's push when those extended options are
    // 0xFF.
    std::uint8_t blood_level_default = 0;
    std::uint8_t rope_pushes_worm_default = 0;
    CountedString<40> local_name;
    // From header format 9: the slot of this machine's player, the low byte of
    // a 32-bit value. WA.exe compares the whole value and nothing in the load
    // clears its upper bytes: after a file below format 9 with players, which
    // sets it to -1, WA.exe refuses every file from format 9 on until one
    // below 9 without players sets it to 0. parse_header reads it with the
    // upper bytes 0, as the game starts with them. Below format 9 the setup
    // sees -1 with players and 0 without.
    std::optional<std::uint8_t> local_slot;
    std::array<std::optional<PlayerSlot>, 13> players;
    AllianceSetup alliances;  // read after the team slots

    friend bool operator==(const MatchSetup&, const MatchSetup&) = default;
};

// ---------------------------------------------------------------- missions

// Whole pixels: a new worm shifts them into its signed 16.16 position and
// compares x signed.
struct SpawnPoint {
    std::int32_t x = 0;
    std::int32_t y = 0;

    friend bool operator==(const SpawnPoint&, const SpawnPoint&) = default;
};

// A worm of the mission's roster. The mission file's Worm<n>_ keys set the
// same values.
struct MissionWorm {
    std::uint16_t initial_health = 0;  // Energy
    std::uint8_t vital = 0;            // Vital, the worm must survive
    // FixedWeapon, a CPU worm's weapon kind, 70 at most. The mission file
    // stores a dword, the header one byte.
    std::uint8_t fixed_weapon = 0;
    std::uint16_t action_radius = 0;   // ActionRadius (CPU worms)
    std::uint8_t artillery_mode = 0;   // ArtileryMode
    std::uint16_t poison = 0;          // DeseasePoints
    std::uint8_t has_spawn = 0;        // PlaceWorm; not 0 places the worm at the spawn point
    // When has_spawn is not 0, below header format 4, or when the build stamp
    // says build 0x90.
    std::optional<SpawnPoint> spawn;

    friend bool operator==(const MissionWorm&, const MissionWorm&) = default;
};

// One of the 6 roster records, read whether its team is present or not.
struct MissionTeam {
    std::uint8_t unknown_1 = 0;
    std::array<MissionWorm, 8> worms;

    friend bool operator==(const MissionTeam&, const MissionTeam&) = default;
};

struct MissionAlliance {
    // Not range-checked here; the turn order reads it signed, as in a match.
    std::int8_t first_team = 0;
    std::array<std::uint8_t, 0x8E> ammo{};
    std::array<std::uint8_t, 0x8E> delays{};

    friend bool operator==(const MissionAlliance&, const MissionAlliance&) = default;
};

// What a mission event does: the mission file's TypeOfEvent, as WA.exe numbers
// it. The names are wh::assets::EventCode's (docs/formats/assets/missions.md,
// section 5.5): 1 to 7 place or show something, 8 to 14 run from the event
// queue, 15 to 18 from the sequence. The header keeps any byte.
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
    WAIT_TURN = 18,  // no mission file gives it
    UNKNOWN_19 = 19,
};

// The payloads WA.exe reads after the code, by the mission file's keys, in the
// order the header holds them. A position is a signed word: the game reads it
// signed and compares a crate's x signed.
struct PlaceObject {  // PLACE_MINE and PLACE_DRUM
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::uint8_t on_ground = 0;  // the mission file stores a dword

    friend bool operator==(const PlaceObject&, const PlaceObject&) = default;
};

struct PlaceWeaponCrate {
    std::uint32_t bonus_points = 0;
    std::uint32_t bonus_turn_extension = 0;
    std::int16_t x = 0;         // negative asks for a random spawn point
    std::int16_t y = 0;
    std::uint8_t contents = 0;  // the weapon kind; the mission file stores a dword
    std::uint32_t ammo = 0;
    std::uint8_t on_ground = 0;
    std::uint8_t marked = 0;
    std::uint8_t vital = 0;

    friend bool operator==(const PlaceWeaponCrate&, const PlaceWeaponCrate&) = default;
};

struct PlaceHealthCrate {
    std::uint32_t bonus_points = 0;
    std::uint32_t bonus_turn_extension = 0;
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::uint32_t health = 0;
    std::uint8_t on_ground = 0;
    std::uint8_t marked = 0;
    std::uint8_t vital = 0;

    friend bool operator==(const PlaceHealthCrate&, const PlaceHealthCrate&) = default;
};

struct PlaceTarget {
    std::uint32_t bonus_points = 0;
    std::uint32_t bonus_turn_extension = 0;
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::uint8_t target_type = 0;  // 0 or 1 from a mission file
    std::uint32_t fall_speed = 0;
    std::uint32_t unknown_1 = 0;  // 0 from a mission file
    std::uint8_t on_ground = 0;
    std::uint8_t marked = 0;
    std::uint8_t vital = 0;

    friend bool operator==(const PlaceTarget&, const PlaceTarget&) = default;
};

struct ShowText {
    CountedString<127> text;  // the language's text, as the mission file chose it

    friend bool operator==(const ShowText&, const ShowText&) = default;
};

// JUMP_TO_TURN's turn number; WAIT_TURN and UNKNOWN_19 read the same dword.
struct TurnNumber {
    std::uint32_t turn = 0;

    friend bool operator==(const TurnNumber&, const TurnNumber&) = default;
};

using EventPayload =
    std::variant<std::monostate, PlaceObject, PlaceWeaponCrate, PlaceHealthCrate, PlaceTarget, ShowText, TurnNumber>;

struct MissionEvent {
    // Stored as a byte; WA.exe switches on the dword it starts, whose other
    // bytes are 0 because the game clears the record before it reads it.
    EventCode code = EventCode::NONE;
    // monostate for the codes with no payload: 0, 6, 8 to 13, 15 to 17 and 20 to 255.
    EventPayload payload;

    friend bool operator==(const MissionEvent&, const MissionEvent&) = default;
};

// An entry of the event queue ([EventNNNN] in the mission file).
struct TimedEvent {
    // The turn it runs in, compared signed with the current turn.
    std::int32_t turn = 0;
    MissionEvent event;

    friend bool operator==(const TimedEvent&, const TimedEvent&) = default;
};

// A mission's state. Its last fields fill the expanded settings in place of
// the scheme expansion a kind 1 match runs.
struct MissionState {
    std::array<MissionTeam, 6> teams;
    std::int8_t lead = 0;                    // not range-checked here; the turn order reads it signed
    std::vector<MissionAlliance> alliances;  // one per alliance in use
    std::vector<TimedEvent> events;          // the event queue, at most 128
    // The sequence ([SequenceNNNN]), at most 128.
    std::vector<MissionEvent> sequence;
    // A value and its flag: a negative byte sets the flag and the word is the
    // value, otherwise the byte is.
    std::int8_t value_byte = 0;
    std::uint16_t value_word = 0;
    std::uint8_t percent = 0;  // WA.exe also keeps (value << 16) / 100
    std::uint16_t unknown_1 = 0;
    std::uint16_t unknown_2 = 0;
    std::array<std::uint8_t, 0x198> unknown_3{};
    // Read as a u32, a u32, a u16 and a u8. Its byte 1, inside the first
    // u32, is the worm-select mode.
    std::array<std::uint8_t, 11> unknown_4{};
    std::optional<std::uint8_t> build_byte;  // only when the build stamp says build 0x8C to 0x8F
    std::array<std::uint8_t, 0x29> unknown_5{};

    friend bool operator==(const MissionState&, const MissionState&) = default;
};

// Header kinds 2 and 3.
struct MissionSetup {
    std::optional<std::int8_t> winning_condition;  // from header format 13 (read signed; -1 below)
    std::uint32_t seed = 0;                         // the match seed
    std::vector<CountedString<16>> player_names;    // at most 13
    MissionState state;

    friend bool operator==(const MissionSetup&, const MissionSetup&) = default;
};

// ---------------------------------------------------------------- every kind

inline constexpr std::uint32_t BUILD_KEY_MASK = 0xEF5B5C49;

// From header format 16. 3.8.1 (build 0x47C) writes key 0xEF5B5835.
struct BuildStamp {
    std::uint32_t key = 0;        // the build is key ^ build_key_mask; -1 without a stamp
    std::uint32_t exe_stamp = 0;  // checked to be there, never read

    [[nodiscard]] std::uint32_t build() const { return key ^ BUILD_KEY_MASK; }

    friend bool operator==(const BuildStamp&, const BuildStamp&) = default;
};

// One of the 6 team slots.
struct TeamSlot {
    std::uint8_t marker = 1;  // any value but 0 (WA.exe writes 1)
    std::int8_t player = 0;   // -100..12
    std::int8_t alliance = 0;  // 0..5
    // The rounds of this match its alliance has won: each round the front end
    // counts adds one to every team of the winner's alliance.
    std::uint8_t wins = 0;
    Name name;
    std::array<Name, 8> worm_names;
    // Not 0 takes the speech bank from the installed data folder, 0 from the
    // game's own.
    std::uint8_t speech_from_data_root = 0;
    CountedString<64> speech_bank;
    std::optional<std::uint8_t> fanfare_built_in;  // from header format 14
    CountedString<64> fanfare;
    std::int8_t worm_count = 1;                       // 1..8
    std::int8_t handicap = 0;                         // scales each worm's starting health (read signed)
    std::uint8_t passive = 0;                    // copied unsigned to the team's roster entry
    std::int8_t store_index = 0;                    // the front end reads it signed
    std::int8_t team_weapon = 0;                    // the match setup reads it signed
    std::int8_t gravestone = -1;                      // -1 the grave below, n >= 0 standard grave n
    std::array<std::uint8_t, 0x400> flag_palette{};   // 256 x 4 bytes, the 4th unused
    std::array<std::uint8_t, 0x154> flag_pixels{};    // 20 x 17
    std::array<std::uint8_t, 0x400> grave_palette{};  // 256 x 4 bytes
    std::array<std::uint8_t, 0x300> grave_pixels{};   // 24 x 32

    friend bool operator==(const TeamSlot&, const TeamSlot&) = default;
};

struct Header {
    std::uint16_t container_format = NEWEST_FORMAT;
    HeaderSummary prefix;                          // summarize: up to the body kind
    std::variant<MatchSetup, MissionSetup> setup;  // MatchSetup for kind 1
    std::optional<BuildStamp> build_stamp;         // from header format 16
    std::array<std::optional<TeamSlot>, 6> teams;  // at least one
    std::vector<std::uint8_t> trailing;            // after the last field; WA.exe never reads it
    // What a file of WORMHEAD's own says of the match beside the chunk, whose
    // container format is then 20.
    std::optional<WormheadPart> wormhead{};

    friend bool operator==(const Header&, const Header&) = default;
};

// WA.exe's reading of a whole header chunk to play it, for container format 2
// to 20: summarize's prefix, then everything after the body kind, with the
// first failure WA.exe throws (original_result gives its value). The optional
// fields hold a value exactly when WA.exe reads them. Other container formats
// give CONTAINER_FORMAT_OUT_OF_RANGE or CONTAINER_FORMAT_UNSUPPORTED, as
// summarize does.
[[nodiscard]] std::expected<Header, HeaderError> parse_header(std::span<const std::uint8_t> header,
                                                              std::uint16_t container_format);

// The header of `file`: its chunk as above, refused where summarize refuses the
// file, and WORMHEAD's part.
[[nodiscard]] std::expected<Header, HeaderError> parse_header(const File& file);

// The chunk parse_header read, byte for byte: write_header(*parse_header(h, f))
// == h. A header built by hand is written when the chunk can hold it as it is
// (each optional field exactly where the layout reads one, names in the form
// the logic version reads, one alliance entry per alliance in use, the
// prefix's size, ...), and refused with a HeaderWriteError otherwise, so
// parse_header reads what it writes either as the same header or as one of
// WA.exe's errors, never as another header. WORMHEAD's part is not in the
// chunk, but one that no file can hold beside it is refused too.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, HeaderWriteError> write_header(const Header& header);

inline constexpr std::size_t EXTENDED_OPTIONS_SIZE = 0x6E;

// WA.exe's check of the extended options of a version 3 scheme: the header's
// extended bytes over WA.exe's defaults, so a check that runs past the
// header's bytes sees defaults.
[[nodiscard]] bool extended_options_valid(std::span<const std::uint8_t, EXTENDED_OPTIONS_SIZE> options);

// The zero bytes WA.exe writes after a mission's state when it records, and
// skips without reading or checking them when it plays: 0 below logic version
// 14, up to 20 from 31.
[[nodiscard]] std::size_t mission_reserved_size(std::int32_t logic_version);

}  // namespace wh::protocol::wagame
