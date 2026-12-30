// SPDX-License-Identifier: GPL-3.0-or-later
// The .WAgame header chunk after its prefix: what WA.exe reads to play a file,
// in its order, and what it writes when it records one.
#include <wh/protocol/wagame_header.hh>

#include <wh/protocol/bytes.hh>

#include <algorithm>
#include <iterator>
#include <utility>
#include <variant>

namespace wh::protocol::wagame {

namespace {

constexpr std::uint32_t SCHEME_MAGIC = 0x4D484353;  // "SCHM"
constexpr std::size_t SCHEME_START_SIZE = 5;         // "SCHM" and the version, counted in the format 20 length
constexpr std::size_t V1_SCHEME_SIZE = 0xD8;
constexpr std::size_t V2_SCHEME_SIZE = 0x124;
constexpr std::uint32_t SHORTEST_V3_LENGTH = 0x12A;  // 0x129 or less is -2
constexpr std::uint32_t LONGEST_V3_LENGTH = 0x197;   // more is -3
constexpr std::size_t STOCKPILING_BYTE = 8;          // scheme bytes the reader tests
constexpr std::size_t WORM_SELECT_BYTE = 9;
constexpr std::uint8_t MOST_MISSION_NAMES = 13;
constexpr std::uint8_t LAST_WEAPON_KIND = 70;  // a mission worm's fixed weapon
constexpr std::uint16_t MOST_MISSION_EVENTS = 0x80;
constexpr std::uint32_t NO_BUILD = 0xFFFFFFFF;           // the build without a build stamp
constexpr std::uint32_t EVERY_SPAWN_BUILD = 0x90;        // reads every mission worm's spawn point
constexpr std::uint32_t FIRST_EXTRA_BYTE_BUILD = 0x8C;  // builds 0x8C to 0x8F read one more settings byte
constexpr std::uint32_t EXTRA_BYTE_BUILDS = 4;

// The extended options WA.exe starts from before a version 3 scheme's bytes go
// over them.
// clang-format off: 16 bytes a row, as a hex dump shows them
constexpr std::array<std::uint8_t, EXTENDED_OPTIONS_SIZE> DEFAULT_EXTENDED_OPTIONS{
    0x00, 0x00, 0x00, 0x00, 0x00, 0x64, 0x00, 0x0f, 0x70, 0x3d, 0x00, 0x00, 0xc2, 0xf5, 0x00, 0x00,
    0xff, 0xff, 0x00, 0x00, 0xff, 0x05, 0x00, 0x01, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x80, 0x80, 0x01, 0x00, 0x00, 0x00, 0x80, 0x00, 0x32,
    0x33, 0x1e, 0xc8, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x05, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x80, 0x80, 0x01, 0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x01, 0x00, 0x07, 0x00, 0x00, 0x01,
};
// clang-format on

// How WA.exe's check of the extended options loads an option, and what it
// allows.
enum class OptionLoad : std::uint8_t {
    U8,
    S8,  // sign-extended
    U16,
    U32,
};

enum class OptionRule : std::uint8_t {
    RANGE,       // low to high: WA.exe's (value - low) <= (high - low), unsigned
    FLAG_OR_80,  // 0, 1 or 0x80
    ZERO_OR_FF,  // 0 or 0xFF
};

struct OptionCheck {
    std::uint8_t offset;
    OptionLoad load;
    OptionRule rule;
    std::int32_t low;
    std::int32_t high;
};

// WA.exe's checks of the extended options in its order, with the options'
// names from wh::assets::ExtendedOption. It also compares the u16 at 0x15 and
// the bytes at 0x18 and 0x6D with their largest value, which always passes.
// clang-format off: one check per line reads as the original's list
constexpr std::array<OptionCheck, 66> OPTION_CHECKS{{
    {0x00, OptionLoad::U32, OptionRule::RANGE, 0, 0},                        // data version
    {0x08, OptionLoad::U32, OptionRule::RANGE, 1, 0xC80000},                 // gravity
    {0x0C, OptionLoad::U32, OptionRule::RANGE, 0, 0x28CCC},                  // terrain friction
    {0x12, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // unrestrict rope
    {0x13, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // place worms by ally
    {0x17, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // sudden death disables select
    {0x19, OptionLoad::U8, OptionRule::RANGE, 0, 3},                         // phased worms, friends
    {0x1A, OptionLoad::U8, OptionRule::RANGE, 0, 3},                         // phased worms, enemies
    {0x1B, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // circular aim
    {0x1C, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // anti-lock aim
    {0x1D, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // anti-lock power
    {0x1E, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // advance worm keeps the hot seat
    {0x1F, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // advance worm any time
    {0x20, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // batty rope
    {0x21, OptionLoad::U8, OptionRule::RANGE, 0, 2},                         // rope roll drops
    {0x22, OptionLoad::U8, OptionRule::ZERO_OR_FF, 0, 0},                    // x impact effect
    {0x23, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // keep control after bumping head
    {0x24, OptionLoad::U8, OptionRule::RANGE, 0, 2},                         // keep control after skimming
    {0x25, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // fall damage after explosions
    {0x26, OptionLoad::U8, OptionRule::FLAG_OR_80, 0, 0},                    // explosions push all objects
    {0x27, OptionLoad::U8, OptionRule::FLAG_OR_80, 0, 0},                    // undetermined crates
    {0x28, OptionLoad::U8, OptionRule::FLAG_OR_80, 0, 0},                    // undetermined fuses
    {0x29, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // pause timer while firing
    {0x2A, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // loss of control keeps the turn
    {0x2B, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // weapons do not end the turn
    {0x2C, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // ... for all weapons
    {0x2D, OptionLoad::U8, OptionRule::FLAG_OR_80, 0, 0},                    // pneumatic drill modification
    {0x2E, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // girder radius assist
    {0x31, OptionLoad::U8, OptionRule::RANGE, 1, 0xFF},                      // petrol touch decay
    {0x32, OptionLoad::U16, OptionRule::RANGE, 1, 0xFFFF},                   // most fires in game
    {0x34, OptionLoad::U32, OptionRule::RANGE, 0, 0x7FFFFFFF},               // most speed
    {0x38, OptionLoad::U32, OptionRule::RANGE, 0, 0x7FFFFFFF},               // most rope speed
    {0x3C, OptionLoad::U32, OptionRule::RANGE, 0, 0x7FFFFFFF},               // most jet pack speed
    {0x40, OptionLoad::U32, OptionRule::RANGE, 0x1000, 0x800000},            // game speed
    {0x44, OptionLoad::U8, OptionRule::FLAG_OR_80, 0, 0},                    // indian rope glitch
    {0x45, OptionLoad::U8, OptionRule::FLAG_OR_80, 0, 0},                    // herd doubling glitch
    {0x46, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // jet pack bungee glitch
    {0x47, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // angle cheat glitch
    {0x48, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // glide glitch
    {0x49, OptionLoad::S8, OptionRule::RANGE, -1, 1},                        // skip walking
    {0x4A, OptionLoad::U8, OptionRule::RANGE, 0, 2},                         // block roofing
    {0x4B, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // floating weapon glitch
    {0x4C, OptionLoad::U32, OptionRule::RANGE, 0, 0x10000},                  // rubberworm bounciness
    {0x50, OptionLoad::U32, OptionRule::RANGE, 0, 0x4000},                   // rubberworm air viscosity
    {0x54, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // ... for worms
    {0x55, OptionLoad::U32, OptionRule::RANGE, 0, 0x10000},                  // rubberworm wind influence
    {0x59, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // ... for worms
    {0x5A, OptionLoad::U8, OptionRule::RANGE, 0, 3},                         // rubberworm gravity type
    {0x5B, OptionLoad::U32, OptionRule::RANGE, -0x40000000, 0x40000000},     // rubberworm gravity strength
    {0x60, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // rubberworm crate shower
    {0x61, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // rubberworm anti-sink
    {0x62, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // rubberworm remember weapons
    {0x63, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // rubberworm extended fuses
    {0x64, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // rubberworm anti-lock aim
    {0x65, OptionLoad::U8, OptionRule::FLAG_OR_80, 0, 0},                    // terrain overlap phasing glitch
    {0x66, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // fractional round timer
    {0x67, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // automatic end of turn retreat
    {0x68, OptionLoad::S8, OptionRule::RANGE, -1, 2},                        // health crates cure poison
    {0x69, OptionLoad::U8, OptionRule::RANGE, 0, 5},                         // rubberworm kaos mod
    {0x6A, OptionLoad::U8, OptionRule::RANGE, 1, 7},                         // sheep heaven
    {0x6B, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // conserve instant utilities
    {0x6C, OptionLoad::U8, OptionRule::RANGE, 0, 1},                         // expedite instant utilities
}};
// clang-format on

// The reserved block after a mission's state: {first logic version, size}
// (WA.exe's recorder keeps the same table). The entry of size 0 ends the
// table.
struct ReservedSize {
    std::int32_t from_logic;
    std::uint8_t size;
};

constexpr std::array<ReservedSize, 8> RESERVED_SIZES{
    {{-4, 0}, {14, 4}, {16, 5}, {23, 8}, {24, 10}, {29, 15}, {31, 20}, {41, 0}}};

// What the header format and the logic version decide. WA.exe tests the
// format unsigned and the logic version signed.
struct Layout {
    std::uint16_t format = 0;
    std::int32_t logic = 0;

    [[nodiscard]] bool has_builtin_scheme() const { return format >= 3; }

    [[nodiscard]] bool spawns_every_worm() const { return format < 4; }

    [[nodiscard]] bool has_local_slot() const { return format >= 9; }

    [[nodiscard]] bool has_winning_condition() const { return format >= 13; }

    [[nodiscard]] bool has_team_byte_97() const { return format >= 14; }

    [[nodiscard]] bool has_build_stamp() const { return format >= 16; }

    [[nodiscard]] bool has_scheme_length() const { return format >= 20; }

    [[nodiscard]] bool raw_names() const { return logic < 10; }                // compared signed

    // From format 12, and (logic + 1) <= 2 unsigned, so -1 to 1.
    [[nodiscard]] bool has_worm_select() const { return format >= 12 && static_cast<std::uint32_t>(logic + 1) <= 2; }
};

Layout layout_of(const HeaderSummary& prefix) { return {prefix.format_version, prefix.logic_version}; }

// The build the stamp names, -1 without one.
std::uint32_t build_of(const std::optional<BuildStamp>& stamp) { return stamp ? stamp->build() : NO_BUILD; }

// A roster worm's spawn point: below header format 4, for build 0x90, or when
// its PlaceWorm byte is set.
bool reads_spawn(const Layout& layout, std::uint32_t build, std::uint8_t has_spawn) {
    return layout.spawns_every_worm() || build == EVERY_SPAWN_BUILD || has_spawn != 0;
}

// (build - 0x8C) < 4, unsigned.
bool reads_extra_settings_byte(std::uint32_t build) { return build - FIRST_EXTRA_BYTE_BUILD < EXTRA_BYTE_BUILDS; }

// Scheme bytes 8 and 9 decide the alliance block. A scheme too short to hold
// them is refused before the alliances, so for the writer they count as 0.
std::uint8_t scheme_byte(const SchemeBlock& scheme, std::size_t index) {
    return index < scheme.data.size() ? scheme.data[index] : std::uint8_t{0};
}

struct Counts {
    std::int32_t teams = 0;      // the present team slots
    std::int32_t alliances = 0;  // the alliances they use
};

// The counts the match setup derives from the teams once they all read: it
// asks for each of 0..5 whether a present team uses it. Every present team's
// alliance is in 0..5.
Counts count_teams(const std::array<std::optional<TeamSlot>, 6>& teams) {
    Counts counts;
    std::array<bool, 6> used{};

    for (const auto& team : teams) {
        if (!team) {
            continue;
        }

        ++counts.teams;
        used[static_cast<std::size_t>(team->alliance)] = true;
    }

    counts.alliances = static_cast<std::int32_t>(std::ranges::count(used, true));
    return counts;
}

// The payload the event reader reads for a code.
EventPayload payload_for(EventCode code) {
    switch (code) {
    case EventCode::PLACE_MINE:
    case EventCode::PLACE_DRUM:
        return PlaceObject{};
    case EventCode::PLACE_WEAPON_CRATE:
        return PlaceWeaponCrate{};
    case EventCode::PLACE_HEALTH_CRATE:
        return PlaceHealthCrate{};
    case EventCode::PLACE_TARGET:
        return PlaceTarget{};
    case EventCode::SHOW_TEXT:
        return ShowText{};
    case EventCode::JUMP_TO_TURN:
    case EventCode::WAIT_TURN:
    case EventCode::UNKNOWN_19:
        return TurnNumber{};
    default:
        return std::monostate{};
    }
}

// ---------------------------------------------------------------- reading

// A cursor over the chunk after the prefix that keeps WA.exe's first
// failure. Once a read runs past the chunk or a check fails, every later
// read gives 0 or nothing and every later check is ignored, so the reading
// code runs straight on and the first failure, the one WA.exe throws, is the
// result.
class ChunkReader {
public:
    explicit ChunkReader(std::span<const std::uint8_t> chunk) : in_(chunk) {}

    [[nodiscard]] std::optional<HeaderError> error() const { return error_; }

    [[nodiscard]] bool failed() const { return error_.has_value(); }

    [[nodiscard]] std::span<const std::uint8_t> rest() const { return in_.rest(); }

    void check(bool valid, HeaderError failure) {
        if (!valid && !failed()) {
            error_ = failure;
        }
    }

    // Every overrun is -2 (each read's own pos + n > size test, unsigned).
    std::uint8_t u8() { return can_read(1) ? in_.u8() : std::uint8_t{0}; }

    std::int8_t s8() { return static_cast<std::int8_t>(u8()); }

    std::uint16_t u16() { return can_read(2) ? in_.u16() : std::uint16_t{0}; }

    std::int16_t s16() { return static_cast<std::int16_t>(u16()); }

    std::uint32_t u32() { return can_read(4) ? in_.u32() : std::uint32_t{0}; }

    std::int32_t s32() { return static_cast<std::int32_t>(u32()); }

    std::vector<std::uint8_t> bytes(std::size_t count) {
        if (!can_read(count)) {
            return {};
        }

        const auto taken = in_.take(count);
        return {taken.begin(), taken.end()};
    }

    template <std::size_t Size>
    std::array<std::uint8_t, Size> bytes() {
        std::array<std::uint8_t, Size> out{};
        std::ranges::copy(bytes(Size), out.begin());
        return out;
    }

    // WA.exe's counted-string reader: the length byte (-2 when none is left),
    // the length against the field (-2), then the bytes (-2).
    template <std::size_t Max>
    CountedString<Max> counted() {
        return {counted_bytes(Max)};
    }

    // A byte range-checked after sign-extending it: (value - low) <= (high -
    // low), compared unsigned.
    std::int8_t s8_in(std::int32_t low, std::int32_t high, HeaderError failure) {
        const std::int8_t value = s8();
        check(static_cast<std::uint32_t>(value - low) <= static_cast<std::uint32_t>(high - low), failure);
        return value;
    }

    // A byte or word with an unsigned upper bound (the range check with low 0,
    // and the inline checks of the mission state).
    std::uint8_t u8_at_most(std::uint8_t highest, HeaderError failure) {
        const std::uint8_t value = u8();
        check(value <= highest, failure);
        return value;
    }

    std::uint16_t u16_at_most(std::uint16_t highest, HeaderError failure) {
        const std::uint16_t value = u16();
        check(value <= highest, failure);
        return value;
    }

private:
    bool can_read(std::size_t count) {
        check(in_.has(count), HeaderError::TRUNCATED);
        return !failed();
    }

    std::vector<std::uint8_t> counted_bytes(std::size_t max) {
        const std::uint8_t length = u8();
        check(length <= max, HeaderError::STRING_TOO_LONG);
        return bytes(length);
    }

    ByteReader in_;
    std::optional<HeaderError> error_;
};

// A team or worm name, as the logic version stores it.
Name read_name(ChunkReader& in, const Layout& layout) {
    if (layout.raw_names()) {
        return in.bytes<17>();
    }

    return in.counted<16>();
}

// A version 3 scheme: the header format, then each end of the length, with
// different results; the bytes; then the extended options over WA.exe's
// defaults.
std::vector<std::uint8_t> read_extended_scheme(ChunkReader& in, std::optional<std::uint32_t> length) {
    in.check(length.has_value(), HeaderError::EXTENDED_SCHEME_BEFORE_FORMAT_20);
    const std::uint32_t total = length.value_or(0);
    in.check(total >= SHORTEST_V3_LENGTH, HeaderError::EXTENDED_SCHEME_TOO_SHORT);
    in.check(total <= LONGEST_V3_LENGTH, HeaderError::EXTENDED_SCHEME_TOO_LONG);
    std::vector<std::uint8_t> data = in.bytes(in.failed() ? std::size_t{0} : total - SCHEME_START_SIZE);
    std::array<std::uint8_t, EXTENDED_OPTIONS_SIZE> options = DEFAULT_EXTENDED_OPTIONS;
    std::ranges::copy(std::span(data).subspan(std::min(data.size(), V2_SCHEME_SIZE)), options.begin());
    in.check(extended_options_valid(options), HeaderError::EXTENDED_OPTIONS_INVALID);
    return data;
}

// The scheme. "SCHM" and the version are one 5-byte read; the magic is checked
// before the version.
SchemeBlock read_scheme(ChunkReader& in, const Layout& layout) {
    SchemeBlock scheme;

    if (layout.has_builtin_scheme()) {
        scheme.builtin = in.s8();
    }

    std::optional<std::uint32_t> length;

    if (layout.has_scheme_length()) {
        length = in.u32();
    }

    const std::uint32_t tag = in.u32();
    scheme.version = static_cast<SchemeVersion>(in.u8());
    in.check(tag == SCHEME_MAGIC, HeaderError::BAD_SCHEME_MAGIC);

    switch (scheme.version) {
    case SchemeVersion::V1:
    case SchemeVersion::V2: {
        const std::size_t size = scheme.version == SchemeVersion::V1 ? V1_SCHEME_SIZE : V2_SCHEME_SIZE;
        // The format 20 length must match before the bytes are read.
        in.check(!length || *length == size + SCHEME_START_SIZE, HeaderError::SCHEME_LENGTH_MISMATCH);
        scheme.data = in.bytes(size);
        break;
    }
    case SchemeVersion::V3:
        scheme.data = read_extended_scheme(in, length);
        break;
    default:
        in.check(false, HeaderError::UNKNOWN_SCHEME_VERSION);
        break;
    }

    return scheme;
}

PlayerSlot read_player(ChunkReader& in, std::uint8_t marker) {
    PlayerSlot player;
    player.marker = marker;
    player.name = in.counted<16>();
    player.client_info = in.counted<48>();
    player.league = in.counted<40>();
    player.machine = in.s16();
    player.team_count = in.u8();
    player.speech_country = in.u32();
    player.flames = in.s8();
    return player;
}

// The checks after the player slots, in WA.exe's order. Two of their inputs
// are not the file's own: below container format 12 the peer count is whatever
// an earlier load left (HeaderSummary::peers), and the local slot is a dword
// whose upper bytes an earlier load can leave set (MatchSetup::local_slot).
// Both are taken as a fresh process has them, 0.
void check_players(ChunkReader& in, const MatchSetup& match, std::size_t present, bool local_present,
                   std::uint8_t peers) {
    in.check(peers == 0 || present >= 2, HeaderError::TOO_FEW_PLAYERS_FOR_PEERS);

    if (present != 0) {
        in.check(match.players[0].has_value(), HeaderError::FIRST_PLAYER_SLOT_EMPTY);
        in.check(local_present, HeaderError::LOCAL_SLOT_NOT_PRESENT);
    } else {
        // WA.exe wants the local slot to be 0; below format 9 it sets it to 0.
        in.check(match.local_slot.value_or(0) == 0, HeaderError::LOCAL_SLOT_NOT_PRESENT);
    }
}

// Kind 1 before the team slots.
MatchSetup read_match_setup(ChunkReader& in, const Layout& layout, std::uint8_t peers) {
    MatchSetup match;
    match.scheme = read_scheme(in, layout);
    match.seed = in.u32();
    match.blood_level_default = in.u8();
    match.rope_pushes_worm_default = in.u8();
    match.local_name = in.counted<40>();

    if (layout.has_local_slot()) {
        match.local_slot = in.u8();
    }

    // Below format 9 there is no local slot to find.
    bool local_present = !match.local_slot.has_value();
    std::size_t present = 0;

    for (std::size_t slot = 0; slot < match.players.size(); ++slot) {
        const std::uint8_t marker = in.u8();
        if (marker == 0) {
            continue;
        }

        ++present;

        if (match.local_slot == static_cast<std::uint8_t>(slot)) {
            local_present = true;
        }

        match.players[slot] = read_player(in, marker);
    }

    check_players(in, match, present, local_present, peers);
    return match;
}

// Kinds 2 and 3 before the team slots.
MissionSetup read_mission_setup(ChunkReader& in, const Layout& layout) {
    MissionSetup mission;

    if (layout.has_winning_condition()) {
        mission.winning_condition = in.s8();
    }

    return mission;
}

// One team slot after its marker.
TeamSlot read_team(ChunkReader& in, const Layout& layout, std::uint8_t marker) {
    TeamSlot team;
    team.marker = marker;
    team.player = in.s8();
    // Stored, then checked: below 13 when not negative, -value <= 100 when negative.
    in.check(team.player >= -100 && team.player <= 12, HeaderError::TEAM_PLAYER_OUT_OF_RANGE);
    team.alliance = in.s8_in(0, 5, HeaderError::TEAM_ALLIANCE_OUT_OF_RANGE);
    team.wins = in.u8();
    team.name = read_name(in, layout);

    for (Name& worm : team.worm_names) {
        worm = read_name(in, layout);
    }

    team.speech_from_data_root = in.u8();
    team.speech_bank = in.counted<64>();

    if (layout.has_team_byte_97()) {
        team.fanfare_built_in = in.u8();
    }

    team.fanfare = in.counted<64>();
    // Read signed, then (value - 1) <= 7 unsigned.
    team.worm_count = in.s8_in(1, 8, HeaderError::WORM_COUNT_OUT_OF_RANGE);
    team.handicap = in.s8();
    team.passive = in.u8();
    team.store_index = in.s8();
    team.team_weapon = in.s8();
    team.gravestone = in.s8();
    team.flag_palette = in.bytes<0x400>();
    team.flag_pixels = in.bytes<0x154>();
    team.grave_palette = in.bytes<0x400>();
    team.grave_pixels = in.bytes<0x300>();
    return team;
}

StockedWeapons read_stock(ChunkReader& in) {
    StockedWeapons stock;
    stock.marker = in.u8();

    if (stock.marker != 0) {
        stock.weapons = in.bytes<0x8E>();
    }

    return stock;
}

// Kind 1 after the team slots. No earlier game reads nothing more; the scheme
// expansion and the alliance draw in between read nothing.
AllianceSetup read_alliances(ChunkReader& in, const Layout& layout, const SchemeBlock& scheme, const Counts& counts) {
    AllianceSetup setup;
    setup.earlier_games = in.u16();

    if (setup.earlier_games == 0) {
        return setup;
    }

    AllianceOrder order;
    order.lead = in.s8_in(0, counts.alliances - 1, HeaderError::LEAD_ALLIANCE_OUT_OF_RANGE);
    const bool stockpiling = scheme_byte(scheme, STOCKPILING_BYTE) != 0;

    for (std::int32_t alliance = 0; alliance < counts.alliances; ++alliance) {
        AllianceEntry entry;
        entry.first_team = in.s8_in(0, counts.teams - 1, HeaderError::FIRST_TEAM_OUT_OF_RANGE);

        if (stockpiling) {
            entry.stock = read_stock(in);
        }

        order.alliances.push_back(entry);
    }

    if (layout.has_worm_select() && scheme_byte(scheme, WORM_SELECT_BYTE) != 0) {
        order.worm_select = in.u8_at_most(1, HeaderError::WORM_SELECT_OUT_OF_RANGE);
    }

    setup.order = std::move(order);
    return setup;
}

// The payloads of the event reader's cases, in its order of reads.
void read_payload(ChunkReader& /*in*/, std::monostate& /*payload*/) {}

void read_payload(ChunkReader& in, PlaceObject& payload) {
    payload.x = in.s16();
    payload.y = in.s16();
    payload.on_ground = in.u8();
}

void read_payload(ChunkReader& in, PlaceWeaponCrate& payload) {
    payload.bonus_points = in.u32();
    payload.bonus_turn_extension = in.u32();
    payload.x = in.s16();
    payload.y = in.s16();
    payload.contents = in.u8();
    payload.ammo = in.u32();
    payload.on_ground = in.u8();
    payload.marked = in.u8();
    payload.vital = in.u8();
}

void read_payload(ChunkReader& in, PlaceHealthCrate& payload) {
    payload.bonus_points = in.u32();
    payload.bonus_turn_extension = in.u32();
    payload.x = in.s16();
    payload.y = in.s16();
    payload.health = in.u32();
    payload.on_ground = in.u8();
    payload.marked = in.u8();
    payload.vital = in.u8();
}

void read_payload(ChunkReader& in, PlaceTarget& payload) {
    payload.bonus_points = in.u32();
    payload.bonus_turn_extension = in.u32();
    payload.x = in.s16();
    payload.y = in.s16();
    payload.target_type = in.u8();
    payload.fall_speed = in.u32();
    payload.unknown_1 = in.u32();
    payload.on_ground = in.u8();
    payload.marked = in.u8();
    payload.vital = in.u8();
}

void read_payload(ChunkReader& in, ShowText& payload) { payload.text = in.counted<127>(); }

void read_payload(ChunkReader& in, TurnNumber& payload) { payload.turn = in.u32(); }

// The event reader: the code byte, then the payload its switch reads for that
// code.
MissionEvent read_event(ChunkReader& in) {
    MissionEvent event;
    event.code = static_cast<EventCode>(in.u8());
    event.payload = payload_for(event.code);
    std::visit([&in](auto& payload) { read_payload(in, payload); }, event.payload);
    return event;
}

// A roster worm.
MissionWorm read_mission_worm(ChunkReader& in, const Layout& layout, std::uint32_t build) {
    MissionWorm worm;
    worm.initial_health = in.u16();
    worm.vital = in.u8();
    worm.fixed_weapon = in.u8_at_most(LAST_WEAPON_KIND, HeaderError::MISSION_FIXED_WEAPON_OUT_OF_RANGE);
    worm.action_radius = in.u16();
    worm.artillery_mode = in.u8();
    worm.poison = in.u16();
    worm.has_spawn = in.u8();

    if (reads_spawn(layout, build, worm.has_spawn)) {
        worm.spawn = SpawnPoint{};
        worm.spawn->x = in.s32();
        worm.spawn->y = in.s32();
    }

    return worm;
}

// The mission-state reader. Neither the lead nor the alliances' first teams
// are range-checked here.
MissionState read_mission_state(ChunkReader& in, const Layout& layout, std::uint32_t build, std::int32_t alliances) {
    MissionState state;
    for (MissionTeam& team : state.teams) {
        team.unknown_1 = in.u8();

        for (MissionWorm& worm : team.worms) {
            worm = read_mission_worm(in, layout, build);
        }
    }

    state.lead = in.s8();

    for (std::int32_t index = 0; index < alliances; ++index) {
        MissionAlliance alliance;
        alliance.first_team = in.s8();
        alliance.ammo = in.bytes<0x8E>();
        alliance.delays = in.bytes<0x8E>();
        state.alliances.push_back(alliance);
    }

    // Each queue is at most 128 long (compared unsigned).
    const std::uint16_t events = in.u16_at_most(MOST_MISSION_EVENTS, HeaderError::MISSION_EVENT_COUNT_OUT_OF_RANGE);
    for (std::uint16_t index = 0; index < events && !in.failed(); ++index) {
        TimedEvent timed;
        timed.turn = in.s32();
        timed.event = read_event(in);
        state.events.push_back(std::move(timed));
    }

    const std::uint16_t sequence = in.u16_at_most(MOST_MISSION_EVENTS, HeaderError::MISSION_EVENT_COUNT_OUT_OF_RANGE);
    for (std::uint16_t index = 0; index < sequence && !in.failed(); ++index) {
        state.sequence.push_back(read_event(in));
    }

    state.value_byte = in.s8();
    state.value_word = in.u16();
    state.percent = in.u8();
    state.unknown_1 = in.u16();
    state.unknown_2 = in.u16();
    state.unknown_3 = in.bytes<0x198>();
    state.unknown_4 = in.bytes<11>();

    if (reads_extra_settings_byte(build)) {
        state.build_byte = in.u8();
    }

    state.unknown_5 = in.bytes<0x29>();
    return state;
}

// Kinds 2 and 3 after the team slots.
void read_mission(ChunkReader& in, const Layout& layout, std::uint32_t build, const Counts& counts,
                  MissionSetup& mission) {
    mission.seed = in.u32();
    const std::uint8_t names = in.u8_at_most(MOST_MISSION_NAMES, HeaderError::MISSION_NAME_COUNT_OUT_OF_RANGE);
    for (std::uint8_t index = 0; index < names; ++index) {
        mission.player_names.push_back(in.counted<16>());
    }

    mission.state = read_mission_state(in, layout, build, counts.alliances);
}

// ---------------------------------------------------------------- writing

// The first pass of write_header: counts the bytes and keeps the first
// reason the chunk cannot hold the header as it is.
class Measure {
public:
    void u8(std::uint8_t /*value*/) { size_ += 1; }

    void u16(std::uint16_t /*value*/) { size_ += 2; }

    void u32(std::uint32_t /*value*/) { size_ += 4; }

    void bytes(std::span<const std::uint8_t> values) { size_ += values.size(); }

    void check(bool holds, HeaderWriteError error) {
        if (!holds && !error_) {
            error_ = error;
        }
    }

    [[nodiscard]] std::size_t size() const { return size_; }

    [[nodiscard]] std::optional<HeaderWriteError> error() const { return error_; }

private:
    std::size_t size_ = 0;
    std::optional<HeaderWriteError> error_;
};

// The second pass: the same calls into the buffer the first one sized, after
// it found nothing to refuse.
class Write : public ByteWriter {
public:
    using ByteWriter::ByteWriter;

    void check(bool /*holds*/, HeaderWriteError /*error*/) {}
};

template <typename Out>
void put_s8(Out& out, std::int8_t value) {
    out.u8(static_cast<std::uint8_t>(value));
}

template <typename Out>
void put_s16(Out& out, std::int16_t value) {
    out.u16(static_cast<std::uint16_t>(value));
}

template <typename Out>
void put_s32(Out& out, std::int32_t value) {
    out.u32(static_cast<std::uint32_t>(value));
}

// A count in a byte or a word: more does not fit.
template <typename Out>
void put_count_u8(Out& out, std::size_t count) {
    out.check(count <= 0xFF, HeaderWriteError::LENGTH_OVERFLOW);
    out.u8(static_cast<std::uint8_t>(count));
}

template <typename Out>
void put_count_u16(Out& out, std::size_t count) {
    out.check(count <= 0xFFFF, HeaderWriteError::LENGTH_OVERFLOW);
    out.u16(static_cast<std::uint16_t>(count));
}

// A field the reader reads exactly when `read` holds.
template <typename Out, typename T, typename Put>
void put_if_read(Out& out, bool read, const std::optional<T>& field, Put put) {
    out.check(read == field.has_value(), HeaderWriteError::FIELD_LAYOUT);

    if (field) {
        put(*field);
    }
}

template <typename Out, std::size_t Max>
void put_counted(Out& out, const CountedString<Max>& text) {
    put_count_u8(out, text.bytes.size());
    out.bytes(text.bytes);
}

// A present slot's marker: 0 would read as an empty slot.
template <typename Out>
void put_marker(Out& out, std::uint8_t marker) {
    out.check(marker != 0, HeaderWriteError::EMPTY_MARKER);
    out.u8(marker);
}

template <typename Out>
void put_name_form(Out& out, const RawName& name) {
    out.bytes(name);
}

template <typename Out>
void put_name_form(Out& out, const CountedString<16>& name) {
    put_counted(out, name);
}

template <typename Out>
void put_name(Out& out, const Name& name, const Layout& layout) {
    out.check(std::holds_alternative<RawName>(name) == layout.raw_names(), HeaderWriteError::NAME_FORM);
    std::visit([&out](const auto& form) { put_name_form(out, form); }, name);
}

// Without the format 20 length a version 1 or 2 scheme is read at its size;
// version 3 and unknown versions are refused there before their bytes.
bool scheme_size_holds(const SchemeBlock& scheme) {
    switch (scheme.version) {
    case SchemeVersion::V1:
        return scheme.data.size() == V1_SCHEME_SIZE;
    case SchemeVersion::V2:
        return scheme.data.size() == V2_SCHEME_SIZE;
    default:
        return true;
    }
}

template <typename Out>
void put_scheme(Out& out, const SchemeBlock& scheme, const Layout& layout) {
    put_if_read(out, layout.has_builtin_scheme(), scheme.builtin, [&out](std::int8_t index) { put_s8(out, index); });

    if (layout.has_scheme_length()) {
        out.u32(static_cast<std::uint32_t>(scheme.data.size() + SCHEME_START_SIZE));
    } else {
        out.check(scheme_size_holds(scheme), HeaderWriteError::SCHEME_SIZE);
    }

    out.u32(SCHEME_MAGIC);
    out.u8(std::to_underlying(scheme.version));
    out.bytes(scheme.data);
}

template <typename Out>
void put_player(Out& out, const PlayerSlot& player) {
    put_marker(out, player.marker);
    put_counted(out, player.name);
    put_counted(out, player.client_info);
    put_counted(out, player.league);
    put_s16(out, player.machine);
    out.u8(player.team_count);
    out.u32(player.speech_country);
    put_s8(out, player.flames);
}

template <typename Out>
void put_before_teams(Out& out, const MatchSetup& match, const Layout& layout) {
    put_scheme(out, match.scheme, layout);
    out.u32(match.seed);
    out.u8(match.blood_level_default);
    out.u8(match.rope_pushes_worm_default);
    put_counted(out, match.local_name);
    put_if_read(out, layout.has_local_slot(), match.local_slot, [&out](std::uint8_t slot) { out.u8(slot); });

    for (const auto& player : match.players) {
        if (player) {
            put_player(out, *player);
        } else {
            out.u8(0);
        }
    }
}

template <typename Out>
void put_before_teams(Out& out, const MissionSetup& mission, const Layout& layout) {
    put_if_read(out, layout.has_winning_condition(), mission.winning_condition,
                [&out](std::int8_t condition) { put_s8(out, condition); });
}

template <typename Out>
void put_team(Out& out, const TeamSlot& team, const Layout& layout) {
    put_marker(out, team.marker);
    put_s8(out, team.player);
    put_s8(out, team.alliance);
    out.u8(team.wins);
    put_name(out, team.name, layout);

    for (const Name& worm : team.worm_names) {
        put_name(out, worm, layout);
    }

    out.u8(team.speech_from_data_root);
    put_counted(out, team.speech_bank);
    put_if_read(out, layout.has_team_byte_97(), team.fanfare_built_in, [&out](std::uint8_t value) { out.u8(value); });
    put_counted(out, team.fanfare);
    put_s8(out, team.worm_count);
    put_s8(out, team.handicap);
    out.u8(team.passive);
    put_s8(out, team.store_index);
    put_s8(out, team.team_weapon);
    put_s8(out, team.gravestone);
    out.bytes(team.flag_palette);
    out.bytes(team.flag_pixels);
    out.bytes(team.grave_palette);
    out.bytes(team.grave_pixels);
}

// The counts the reader takes after the teams. A present team with an alliance
// outside 0..5 is refused before them, and then there are no counts to hold
// the alliance entries to.
std::optional<Counts> readable_counts(const std::array<std::optional<TeamSlot>, 6>& teams) {
    const auto unreadable = [](const auto& team) { return team && (team->alliance < 0 || team->alliance > 5); };
    if (std::ranges::any_of(teams, unreadable)) {
        return std::nullopt;
    }

    return count_teams(teams);
}

template <typename Out>
void check_alliance_count(Out& out, std::size_t entries, const std::optional<Counts>& counts) {
    out.check(!counts || entries == static_cast<std::size_t>(counts->alliances), HeaderWriteError::ALLIANCE_COUNT);
}

template <typename Out>
void put_stock(Out& out, const StockedWeapons& stock) {
    out.u8(stock.marker);
    put_if_read(out, stock.marker != 0, stock.weapons,
                [&out](const std::array<std::uint8_t, 0x8E>& weapons) { out.bytes(weapons); });
}

// What each kind of header holds after the team slots.
struct AfterTeams {
    Layout layout;
    std::optional<Counts> counts;
    std::uint32_t build = NO_BUILD;
};

template <typename Out>
void put_after_teams(Out& out, const MatchSetup& match, const AfterTeams& after) {
    const AllianceSetup& setup = match.alliances;
    out.u16(setup.earlier_games);
    out.check((setup.earlier_games != 0) == setup.order.has_value(), HeaderWriteError::FIELD_LAYOUT);

    if (!setup.order) {
        return;
    }

    const AllianceOrder& order = *setup.order;
    put_s8(out, order.lead);
    check_alliance_count(out, order.alliances.size(), after.counts);
    const bool stockpiling = scheme_byte(match.scheme, STOCKPILING_BYTE) != 0;

    for (const AllianceEntry& entry : order.alliances) {
        put_s8(out, entry.first_team);
        put_if_read(out, stockpiling, entry.stock, [&out](const StockedWeapons& stock) { put_stock(out, stock); });
    }

    const bool worm_select = after.layout.has_worm_select() && scheme_byte(match.scheme, WORM_SELECT_BYTE) != 0;
    put_if_read(out, worm_select, order.worm_select, [&out](std::uint8_t value) { out.u8(value); });
}

template <typename Out>
void put_payload(Out& /*out*/, const std::monostate& /*payload*/) {}

template <typename Out>
void put_payload(Out& out, const PlaceObject& payload) {
    put_s16(out, payload.x);
    put_s16(out, payload.y);
    out.u8(payload.on_ground);
}

template <typename Out>
void put_payload(Out& out, const PlaceWeaponCrate& payload) {
    out.u32(payload.bonus_points);
    out.u32(payload.bonus_turn_extension);
    put_s16(out, payload.x);
    put_s16(out, payload.y);
    out.u8(payload.contents);
    out.u32(payload.ammo);
    out.u8(payload.on_ground);
    out.u8(payload.marked);
    out.u8(payload.vital);
}

template <typename Out>
void put_payload(Out& out, const PlaceHealthCrate& payload) {
    out.u32(payload.bonus_points);
    out.u32(payload.bonus_turn_extension);
    put_s16(out, payload.x);
    put_s16(out, payload.y);
    out.u32(payload.health);
    out.u8(payload.on_ground);
    out.u8(payload.marked);
    out.u8(payload.vital);
}

template <typename Out>
void put_payload(Out& out, const PlaceTarget& payload) {
    out.u32(payload.bonus_points);
    out.u32(payload.bonus_turn_extension);
    put_s16(out, payload.x);
    put_s16(out, payload.y);
    out.u8(payload.target_type);
    out.u32(payload.fall_speed);
    out.u32(payload.unknown_1);
    out.u8(payload.on_ground);
    out.u8(payload.marked);
    out.u8(payload.vital);
}

template <typename Out>
void put_payload(Out& out, const ShowText& payload) {
    put_counted(out, payload.text);
}

template <typename Out>
void put_payload(Out& out, const TurnNumber& payload) {
    out.u32(payload.turn);
}

template <typename Out>
void put_event(Out& out, const MissionEvent& event) {
    out.u8(std::to_underlying(event.code));
    out.check(event.payload.index() == payload_for(event.code).index(), HeaderWriteError::EVENT_PAYLOAD);
    std::visit([&out](const auto& payload) { put_payload(out, payload); }, event.payload);
}

template <typename Out>
void put_mission_worm(Out& out, const MissionWorm& worm, const AfterTeams& after) {
    out.u16(worm.initial_health);
    out.u8(worm.vital);
    out.u8(worm.fixed_weapon);
    out.u16(worm.action_radius);
    out.u8(worm.artillery_mode);
    out.u16(worm.poison);
    out.u8(worm.has_spawn);
    put_if_read(out, reads_spawn(after.layout, after.build, worm.has_spawn), worm.spawn,
                [&out](const SpawnPoint& spawn) {
                    put_s32(out, spawn.x);
                    put_s32(out, spawn.y);
                });
}

template <typename Out>
void put_mission_state(Out& out, const MissionState& state, const AfterTeams& after) {
    for (const MissionTeam& team : state.teams) {
        out.u8(team.unknown_1);

        for (const MissionWorm& worm : team.worms) {
            put_mission_worm(out, worm, after);
        }
    }

    put_s8(out, state.lead);
    check_alliance_count(out, state.alliances.size(), after.counts);

    for (const MissionAlliance& alliance : state.alliances) {
        put_s8(out, alliance.first_team);
        out.bytes(alliance.ammo);
        out.bytes(alliance.delays);
    }

    put_count_u16(out, state.events.size());

    for (const TimedEvent& timed : state.events) {
        put_s32(out, timed.turn);
        put_event(out, timed.event);
    }

    put_count_u16(out, state.sequence.size());

    for (const MissionEvent& event : state.sequence) {
        put_event(out, event);
    }

    put_s8(out, state.value_byte);
    out.u16(state.value_word);
    out.u8(state.percent);
    out.u16(state.unknown_1);
    out.u16(state.unknown_2);
    out.bytes(state.unknown_3);
    out.bytes(state.unknown_4);
    put_if_read(out, reads_extra_settings_byte(after.build), state.build_byte,
                [&out](std::uint8_t value) { out.u8(value); });
    out.bytes(state.unknown_5);
}

template <typename Out>
void put_after_teams(Out& out, const MissionSetup& mission, const AfterTeams& after) {
    out.u32(mission.seed);
    put_count_u8(out, mission.player_names.size());

    for (const auto& name : mission.player_names) {
        put_counted(out, name);
    }

    put_mission_state(out, mission.state, after);
}

// Body kinds outside 1..3 are refused before the setup is read.
bool setup_fits_kind(const Header& header) {
    const BodyKind kind = header.prefix.kind;
    if (kind < BodyKind::MATCH || kind > BodyKind::MISSION_CONDITION_1_OR_3) {
        return true;
    }

    return (kind == BodyKind::MATCH) == std::holds_alternative<MatchSetup>(header.setup);
}

// The order WA.exe writes the header in when it records, the reader's.
template <typename Out>
void put_header(Out& out, const Header& header, std::span<const std::uint8_t> prefix) {
    const Layout layout = layout_of(header.prefix);
    out.bytes(prefix);
    out.check(setup_fits_kind(header), HeaderWriteError::SETUP_KIND);
    std::visit([&out, &layout](const auto& setup) { put_before_teams(out, setup, layout); }, header.setup);
    put_if_read(out, layout.has_build_stamp(), header.build_stamp, [&out](const BuildStamp& stamp) {
        out.u32(stamp.key);
        out.u32(stamp.exe_stamp);
    });

    for (const auto& team : header.teams) {
        if (team) {
            put_team(out, *team, layout);
        } else {
            out.u8(0);
        }
    }

    const AfterTeams after{layout, readable_counts(header.teams), build_of(header.build_stamp)};
    std::visit([&out, &after](const auto& setup) { put_after_teams(out, setup, after); }, header.setup);
    out.bytes(header.trailing);
}

// The extended options' loads: zero- or sign-extended to 32 bits.
std::uint32_t load(std::span<const std::uint8_t, EXTENDED_OPTIONS_SIZE> options, const OptionCheck& check) {
    ByteReader in(std::span<const std::uint8_t>(options).subspan(check.offset));

    switch (check.load) {
    case OptionLoad::U8:
        return in.u8();
    case OptionLoad::S8:
        return static_cast<std::uint32_t>(std::int32_t{in.s8()});
    case OptionLoad::U16:
        return in.u16();
    default:  // OptionLoad::U32
        return in.u32();
    }
}

bool passes(std::span<const std::uint8_t, EXTENDED_OPTIONS_SIZE> options, const OptionCheck& check) {
    const std::uint32_t value = load(options, check);

    switch (check.rule) {
    case OptionRule::FLAG_OR_80:
        return value <= 1 || value == 0x80;
    case OptionRule::ZERO_OR_FF:
        return value == 0 || value == 0xFF;
    default:  // OptionRule::RANGE
        return value - static_cast<std::uint32_t>(check.low) <=
               static_cast<std::uint32_t>(check.high) - static_cast<std::uint32_t>(check.low);
    }
}

}  // namespace

std::expected<Header, HeaderError> parse_header(std::span<const std::uint8_t> header, std::uint16_t container_format) {
    const auto prefix = summarize(header, container_format);
    if (!prefix) {
        return std::unexpected(prefix.error());
    }

    const Layout layout = layout_of(*prefix);
    ChunkReader in(header.subspan(prefix->size));
    Header result;
    result.container_format = container_format;
    result.prefix = *prefix;

    if (prefix->kind == BodyKind::MATCH) {
        result.setup = read_match_setup(in, layout, prefix->peers);
    } else {
        result.setup = read_mission_setup(in, layout);
    }

    if (layout.has_build_stamp()) {
        BuildStamp stamp;
        stamp.key = in.u32();
        stamp.exe_stamp = in.u32();
        result.build_stamp = stamp;
    }

    for (auto& team : result.teams) {
        const std::uint8_t marker = in.u8();
        if (marker != 0) {
            team = read_team(in, layout, marker);
        }
    }

    in.check(std::ranges::any_of(result.teams, [](const auto& team) { return team.has_value(); }),
             HeaderError::NO_TEAMS);

    // What follows depends on every team's alliance; on a failure nothing more is read.
    if (const auto error = in.error()) {
        return std::unexpected(*error);
    }

    const Counts counts = count_teams(result.teams);

    if (auto* match = std::get_if<MatchSetup>(&result.setup)) {
        match->alliances = read_alliances(in, layout, match->scheme, counts);
    } else {
        read_mission(in, layout, build_of(result.build_stamp), counts, std::get<MissionSetup>(result.setup));
    }

    if (const auto error = in.error()) {
        return std::unexpected(*error);
    }

    const auto rest = in.rest();
    result.trailing.assign(rest.begin(), rest.end());
    return result;
}

std::expected<Header, HeaderError> parse_header(const File& file) {
    if (const auto prefix = summarize(file); !prefix) {
        return std::unexpected(prefix.error());
    }

    auto header = parse_header(file.header, chunk_format(file.container_format));
    if (header) {
        header->wormhead = file.wormhead;
    }

    return header;
}

std::expected<std::vector<std::uint8_t>, HeaderWriteError> write_header(const Header& header) {
    if (header.wormhead &&
        (header.wormhead->rules.empty() || header.container_format != NEWEST_FORMAT || header.prefix.recorded_online)) {
        return std::unexpected(HeaderWriteError::WORMHEAD_PART);
    }

    const auto prefix = write_prefix(header.prefix, header.container_format);
    if (!prefix) {
        return std::unexpected(prefix.error());
    }

    Measure measure;
    put_header(measure, header, *prefix);

    if (const auto error = measure.error()) {
        return std::unexpected(*error);
    }

    std::vector<std::uint8_t> chunk(measure.size());
    Write out(chunk);
    put_header(out, header, *prefix);
    return chunk;
}

bool extended_options_valid(std::span<const std::uint8_t, EXTENDED_OPTIONS_SIZE> options) {
    return std::ranges::all_of(OPTION_CHECKS, [options](const OptionCheck& check) { return passes(options, check); });
}

std::size_t mission_reserved_size(std::int32_t logic_version) {
    // The size of the entry before the first one past the logic version or of
    // size 0, the first entry not counted.
    const auto ends = [logic_version](const ReservedSize& entry) {
        return entry.size == 0 || entry.from_logic > logic_version;
    };
    const auto end = std::ranges::find_if(std::next(RESERVED_SIZES.begin()), RESERVED_SIZES.end(), ends);
    return std::prev(end)->size;
}

}  // namespace wh::protocol::wagame
