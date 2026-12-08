// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::team: the WG.WGT layout field by field, custom graves, the
// unlock bits, the count rules, every truncation, the descrambler, the
// lobby and roster values, and flag and grave BMPs.
#include <wh/assets/game_files/team.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

using wh::assets::CustomGrave;
using wh::assets::FlagPicture;
using wh::assets::GravePicture;
using wh::assets::Medal;
using wh::assets::Rgb;
using wh::assets::Team;
using wh::assets::TeamFile;
using wh::assets::TeamFileError;
using wh::assets::TeamFileWarning;
using wh::assets::TeamIssue;
using wh::assets::TeamPaletteEntry;
using wh::assets::TeamPictureError;
using wh::assets::TeamStatistic;
using wh::assets::TeamUnlock;
using wh::assets::TeamWeapon;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

constexpr std::size_t HEADER_SIZE = wh::assets::TEAM_FILE_HEADER_SIZE;
constexpr std::size_t RECORD_SIZE = wh::assets::TEAM_RECORD_SIZE;
constexpr std::size_t GRAVE_BLOCK = wh::assets::TEAM_CUSTOM_GRAVE_SIZE;

// Record offsets for a team without a custom grave.
constexpr std::size_t NAME_AT = 0x000;
constexpr std::size_t WORMS_AT = 0x011;
constexpr std::size_t CPU_AT = 0x099;
constexpr std::size_t SPEECH_AT = 0x09A;
constexpr std::size_t SPEECH_BUILT_IN_AT = 0x0BA;
constexpr std::size_t FANFARE_AT = 0x0BB;
constexpr std::size_t FANFARE_BUILT_IN_AT = 0x0DB;
constexpr std::size_t GRAVE_AT = 0x0DC;
constexpr std::size_t WEAPON_AT = 0x0DD;
constexpr std::size_t STATS_AT = 0x0DE;
constexpr std::size_t MISSIONS_AT = 0x106;
constexpr std::size_t FLAG_FILE_AT = 0x20E;
constexpr std::size_t FLAG_BUILT_IN_AT = 0x22E;
constexpr std::size_t FLAG_PALETTE_AT = 0x22F;
constexpr std::size_t FLAG_PIXELS_AT = 0x62F;
constexpr std::size_t RANK_AT = 0x783;
constexpr std::size_t SCORES_AT = 0x784;
constexpr std::size_t MEDALS_AT = 0x7C4;
constexpr std::size_t TAIL_AT = 0x7D4;

std::uint32_t u32_at(const Bytes& bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) | (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

std::uint8_t low_byte(std::size_t value) { return static_cast<std::uint8_t>(value & 0xFF); }

// A team with a distinct value in every field.
Team sample_team() {
    Team team;
    team.name = wh::assets::make_team_name("Sample");

    for (std::size_t index = 0; index < team.worm_names.size(); ++index) {
        team.worm_names[index] = wh::assets::make_team_name(std::string("Worm ") + static_cast<char>('A' + index));
    }

    team.cpu_level = 3;
    team.speech_bank = wh::assets::make_team_path("Thespian");
    team.speech_bank_built_in = 1;
    team.fanfare = wh::assets::make_team_path("Funny-machine");
    team.fanfare_built_in = 1;
    team.grave = 4;
    team.team_weapon = TeamWeapon::HOLY_GRENADE;

    for (std::size_t index = 0; index < team.statistics.size(); ++index) {
        team.statistics[index] = {static_cast<std::uint32_t>(index + 1), static_cast<std::uint32_t>(index + 100)};
    }

    team.missions[0] = {2, {0, 0, 0}, Medal::SILVER};
    team.missions[32] = {0x7F, {0, 0, 0}, Medal::GOLD};
    team.flag_file = wh::assets::make_team_path("United Kingdom");
    team.flag_built_in = 1;

    for (std::size_t index = 0; index < team.flag.palette.size(); ++index) {
        team.flag.palette[index] = {Rgb{low_byte(index), low_byte(index + 1), low_byte(index + 2)}, 0};
    }

    for (std::size_t index = 0; index < team.flag.pixels.size(); ++index) {
        team.flag.pixels[index] = low_byte(index * 7);
    }

    team.deathmatch_rank = 9;
    team.training_scores[0] = -5;
    team.training_scores[15] = 123456;
    team.training_medals[5] = 3;
    team.tail.fill(0xCC);
    return team;
}

CustomGrave sample_grave() {
    CustomGrave grave;
    grave.file = wh::assets::make_team_path("skull");

    for (std::size_t index = 0; index < grave.picture.palette.size(); ++index) {
        grave.picture.palette[index] = {Rgb{low_byte(255 - index), 1, 2}, 0};
    }

    for (std::size_t index = 0; index < grave.picture.pixels.size(); ++index) {
        grave.picture.pixels[index] = low_byte(index);
    }

    return grave;
}

Team custom_grave_team() {
    Team team = sample_team();
    team.grave = -1;
    team.custom_grave = sample_grave();
    return team;
}

Bytes write(const TeamFile& file) {
    const auto bytes = wh::assets::write_team_file(file);
    REQUIRE(bytes.has_value());
    return *bytes;
}

TeamFile file_of(std::vector<Team> teams) {
    TeamFile file;
    file.teams = std::move(teams);
    return file;
}

wh::assets::TeamFileRead read(const Bytes& bytes) {
    auto loaded = wh::assets::read_team_file(bytes);
    REQUIRE(loaded.has_value());
    return std::move(*loaded);
}

wh::assets::TeamFileFailure read_failure(const Bytes& bytes) {
    auto loaded = wh::assets::read_team_file(bytes);
    REQUIRE_FALSE(loaded.has_value());
    return std::move(loaded.error());
}

// One input descramble_team_file turns into `plain` (whose first two bytes
// it replaces with "WG"). WA.exe has no scrambler; this inverts the
// descrambler, choosing the two overwritten bytes so the running sum ends
// at 0 (the descrambler's shift drops the top bit).
Bytes scramble(const Bytes& plain, std::uint8_t seed) {
    if (plain.size() < 2) {
        return plain;
    }

    for (std::uint32_t first = 0; first < 256; ++first) {
        Bytes values = plain;
        values[0] = static_cast<std::uint8_t>(first);
        const std::uint32_t rest = std::accumulate(values.begin() + 2, values.end(), std::uint32_t{0});
        values[1] = static_cast<std::uint8_t>(0x200 - ((first + rest) & 0xFF));
        Bytes sums(values.size());
        std::uint8_t sum = 0;

        for (std::size_t index = 0; index < values.size(); ++index) {
            sums[index] = sum = static_cast<std::uint8_t>(sum + values[index]);
        }

        Bytes scrambled(values.size());
        scrambled.back() = static_cast<std::uint8_t>(sums.back() << 1);

        for (std::size_t index = values.size() - 1; index-- > 0;) {
            scrambled[index] = static_cast<std::uint8_t>(sums[index] + scrambled[index + 1]);
        }

        scrambled[0] = static_cast<std::uint8_t>(scrambled[0] + seed);

        if (scrambled[0] != 'W' || scrambled[1] != 'G') {
            return scrambled;
        }
    }

    FAIL("no scrambled form");
    return {};
}

// An 8-bit BMP as the retail flags and graves are stored: bottom-up rows, a
// colour table of `colours` entries (0 meaning 256) right before the pixels.
// Colour i is {i, 255 - i, 7} and pixel (x, y) is x + y.
Bytes bmp(std::int32_t width, std::int32_t height, std::uint32_t colours = 0) {
    const std::uint32_t table = colours == 0 ? 256 : colours;
    const auto rows = static_cast<std::uint32_t>(height < 0 ? -height : height);
    const auto stride = static_cast<std::uint32_t>((width + 3) / 4 * 4);
    BytesBuilder builder;
    builder.text("BM").u32(54 + table * 4 + stride * rows).u32(0).u32(54 + table * 4);
    builder.u32(40).u32(static_cast<std::uint32_t>(width)).u32(static_cast<std::uint32_t>(height)).u16(1).u16(8);
    builder.u32(0).u32(stride * rows).u32(2835).u32(2835).u32(colours).u32(0);

    for (std::uint32_t index = 0; index < table; ++index) {
        builder.u8(7).u8(static_cast<std::uint8_t>(255 - index)).u8(static_cast<std::uint8_t>(index)).u8(0);
    }

    for (std::uint32_t row = 0; row < rows; ++row) {
        const std::uint32_t y = height < 0 ? row : rows - 1 - row;

        for (std::uint32_t x = 0; x < stride; ++x) {
            builder.u8(static_cast<std::uint8_t>(x + y));
        }
    }

    return builder.take();
}

}  // namespace

TEST_CASE("a team record is 2032 bytes in WA.exe's field order", "[team]") {
    TeamFile file = file_of({sample_team()});
    file.missions_won = 12;
    const Bytes bytes = write(file);
    REQUIRE(bytes.size() == HEADER_SIZE + RECORD_SIZE);
    CHECK(Bytes(bytes.begin(), bytes.begin() + HEADER_SIZE) == Bytes{'W', 'G', 'T', 12, 4, 1, 0, 0, 0, 0, 0});

    const auto at = [&](std::size_t offset) { return bytes[HEADER_SIZE + offset]; };
    CHECK(at(NAME_AT) == 'S');
    CHECK(at(NAME_AT + 6) == 0);
    CHECK(at(WORMS_AT) == 'W');
    CHECK(at(WORMS_AT + (std::size_t{17} * 7) + 5) == 'H');
    CHECK(at(CPU_AT) == 3);
    CHECK(at(SPEECH_AT) == 'T');
    CHECK(at(SPEECH_BUILT_IN_AT) == 1);
    CHECK(at(FANFARE_AT) == 'F');
    CHECK(at(FANFARE_BUILT_IN_AT) == 1);
    CHECK(at(GRAVE_AT) == 4);
    CHECK(at(WEAPON_AT) == 6);
    CHECK(u32_at(bytes, HEADER_SIZE + STATS_AT) == 1);
    CHECK(u32_at(bytes, HEADER_SIZE + STATS_AT + 4) == 100);
    CHECK(u32_at(bytes, HEADER_SIZE + STATS_AT + (std::size_t{8} * 4) + 4) == 104);
    CHECK(at(MISSIONS_AT) == 2);
    CHECK(u32_at(bytes, HEADER_SIZE + MISSIONS_AT + 4) == 2);
    CHECK(at(MISSIONS_AT + (std::size_t{8} * 32)) == 0x7F);
    CHECK(at(FLAG_FILE_AT) == 'U');
    CHECK(at(FLAG_BUILT_IN_AT) == 1);
    // Palette entries are red, green, blue, 0.
    constexpr std::size_t ENTRY_10 = FLAG_PALETTE_AT + (std::size_t{4} * 10);
    CHECK(at(ENTRY_10) == 10);
    CHECK(at(ENTRY_10 + 1) == 11);
    CHECK(at(ENTRY_10 + 2) == 12);
    CHECK(at(ENTRY_10 + 3) == 0);
    CHECK(at(FLAG_PIXELS_AT + 1) == 7);
    CHECK(at(RANK_AT) == 9);
    CHECK(u32_at(bytes, HEADER_SIZE + SCORES_AT) == 0xFFFFFFFB);
    CHECK(u32_at(bytes, HEADER_SIZE + SCORES_AT + 60) == 123456);
    CHECK(at(MEDALS_AT + 5) == 3);
    CHECK(at(TAIL_AT) == 0xCC);

    const auto loaded = read(bytes);
    CHECK(loaded.warnings.empty());
    CHECK(loaded.file == file);
}

TEST_CASE("a negative grave inserts the custom grave's name, palette and pixels", "[team]") {
    const Bytes bytes = write(file_of({custom_grave_team(), sample_team()}));
    REQUIRE(bytes.size() == HEADER_SIZE + RECORD_SIZE + GRAVE_BLOCK + RECORD_SIZE);
    const auto at = [&](std::size_t offset) { return bytes[HEADER_SIZE + offset]; };
    CHECK(at(GRAVE_AT) == 0xFF);
    CHECK(at(GRAVE_AT + 1) == 's');                      // file name
    CHECK(at(GRAVE_AT + 1 + 32) == 255);                 // palette entry 0, red
    CHECK(at(GRAVE_AT + 1 + 32 + 1024 + 5) == 5);        // pixel 5
    CHECK(at(WEAPON_AT + GRAVE_BLOCK) == 6);             // later fields move by 1824
    CHECK(at(TAIL_AT + GRAVE_BLOCK) == 0xCC);
    CHECK(bytes[HEADER_SIZE + RECORD_SIZE + GRAVE_BLOCK] == 'S');  // the next team

    const auto loaded = read(bytes);
    REQUIRE(loaded.file.teams.size() == 2);
    CHECK(loaded.file.teams[0] == custom_grave_team());
    CHECK(loaded.file.teams[0].record_size() == RECORD_SIZE + GRAVE_BLOCK);
    CHECK(loaded.file.teams[1].record_size() == RECORD_SIZE);
    CHECK_FALSE(loaded.file.teams[1].custom_grave.has_value());
}

TEST_CASE("any negative grave carries a block, and a missing one is written as zeros", "[team]") {
    Team team = sample_team();
    team.grave = -100;
    const Bytes bytes = write(file_of({team}));
    REQUIRE(bytes.size() == HEADER_SIZE + RECORD_SIZE + GRAVE_BLOCK);
    CHECK(std::ranges::all_of(bytes.begin() + HEADER_SIZE + GRAVE_AT + 1,
                              bytes.begin() + HEADER_SIZE + GRAVE_AT + 1 + GRAVE_BLOCK, [](auto b) { return b == 0; }));
    const auto loaded = read(bytes);
    REQUIRE(loaded.file.teams[0].custom_grave.has_value());
    CHECK(loaded.file.teams[0].custom_grave.value() == CustomGrave{});

    // A block on a non-negative grave is not written.
    Team built_in = sample_team();
    built_in.custom_grave = sample_grave();
    CHECK(write(file_of({built_in})).size() == HEADER_SIZE + RECORD_SIZE);
}

TEST_CASE("each unlock bit maps to its unlock id, and undefined bits are dropped", "[team]") {
    struct Bit {
        std::size_t byte;
        std::uint8_t mask;
        TeamUnlock unlock;
    };

    constexpr std::array<Bit, 19> BITS{{
        {6, 0x01, TeamUnlock::WEAPON_EDITOR_03}, {6, 0x02, TeamUnlock::WEAPON_EDITOR_04},
        {6, 0x04, TeamUnlock::WEAPON_EDITOR_05}, {6, 0x08, TeamUnlock::WEAPON_EDITOR_06},
        {6, 0x10, TeamUnlock::WEAPON_EDITOR_07}, {7, 0x01, TeamUnlock::WEAPON_EDITOR_08},
        {7, 0x02, TeamUnlock::WEAPON_EDITOR_10}, {7, 0x04, TeamUnlock::WEAPON_EDITOR_11},
        {7, 0x08, TeamUnlock::WEAPON_EDITOR_12}, {7, 0x10, TeamUnlock::WEAPON_EDITOR_09},
        {8, 0x01, TeamUnlock::GOD_WORMS},        {8, 0x02, TeamUnlock::BLOOD},
        {8, 0x04, TeamUnlock::SHEEP_HEAVEN},     {9, 0x01, TeamUnlock::INDESTRUCTIBLE_LAND},
        {9, 0x02, TeamUnlock::UNKNOWN_14},       {10, 0x01, TeamUnlock::UNKNOWN_15},
        {10, 0x02, TeamUnlock::UNKNOWN_16},      {10, 0x04, TeamUnlock::UNKNOWN_17},
        {10, 0x08, TeamUnlock::UNKNOWN_18},
    }};

    for (const Bit& bit : BITS) {
        Bytes bytes{'W', 'G', 'T', 0, 4, 0, 0, 0, 0, 0, 0};
        bytes[bit.byte] = bit.mask;
        const auto loaded = read(bytes);
        CHECK(loaded.warnings.empty());

        for (std::size_t id = 0; id < wh::assets::TEAM_UNLOCK_COUNT; ++id) {
            CHECK(loaded.file.unlocks.granted[id] == (id == std::to_underlying(bit.unlock)));
        }

        CHECK(write(loaded.file) == bytes);
    }

    const Bytes all{'W', 'G', 'T', 0, 4, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const auto loaded = read(all);
    CHECK(loaded.warnings == std::vector{TeamFileWarning::UNDEFINED_UNLOCK_BITS});
    CHECK(std::ranges::all_of(loaded.file.unlocks.granted, [](bool granted) { return granted; }));
    CHECK(write(loaded.file) == Bytes{'W', 'G', 'T', 0, 4, 0, 0x1F, 0x1F, 0x07, 0x03, 0x0F});
}

TEST_CASE("the version byte is ignored and written as 4", "[team]") {
    const auto loaded = read({'W', 'G', 'T', 0xFF, 9, 0, 0, 0, 0, 0, 0});
    CHECK(loaded.file.version == 9);
    CHECK(loaded.file.missions_won == -1);
    CHECK(write(loaded.file) == Bytes{'W', 'G', 'T', 0xFF, 4, 0, 0, 0, 0, 0, 0});
}

TEST_CASE("a count above 32 reads 32 teams", "[team]") {
    Bytes bytes = write(file_of(std::vector<Team>(32, sample_team())));
    const Bytes record(bytes.end() - static_cast<std::ptrdiff_t>(RECORD_SIZE), bytes.end());
    bytes.insert(bytes.end(), record.begin(), record.end());
    bytes[5] = 33;
    const auto loaded = read(bytes);
    CHECK(loaded.file.teams.size() == 32);
    CHECK(loaded.warnings == std::vector{TeamFileWarning::COUNT_CLAMPED, TeamFileWarning::TRAILING_BYTES});

    bytes[5] = 0x7F;  // still 32: the file is not read past the 32nd team
    CHECK(read(bytes).file.teams.size() == 32);
}

TEST_CASE("a negative count reads no teams", "[team]") {
    for (const std::uint8_t count : {std::uint8_t{0x80}, std::uint8_t{0xFF}}) {
        Bytes bytes = write(file_of({sample_team()}));
        bytes[5] = count;
        const auto loaded = read(bytes);
        CHECK(loaded.file.teams.empty());
        CHECK(loaded.warnings == std::vector{TeamFileWarning::NEGATIVE_COUNT, TeamFileWarning::TRAILING_BYTES});
    }
}

TEST_CASE("a file cut inside a record is a format error, inside a custom grave a silent stop", "[team]") {
    const Team first = sample_team();
    const Bytes bytes = write(file_of({first, custom_grave_team()}));
    const std::size_t second = HEADER_SIZE + RECORD_SIZE;
    const std::size_t block_start = second + GRAVE_AT + 1;
    for (std::size_t size = HEADER_SIZE; size < bytes.size(); ++size) {
        const auto failure = read_failure(Bytes(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size)));
        const bool in_block = size >= block_start && size < block_start + GRAVE_BLOCK;
        CHECK(failure.error == (in_block ? TeamFileError::TRUNCATED_CUSTOM_GRAVE : TeamFileError::TRUNCATED_RECORD));
        CHECK(failure.team == (size < second ? std::size_t{0} : std::size_t{1}));
        CHECK(failure.partial.teams == (size < second ? std::vector<Team>{} : std::vector<Team>{first}));
    }
}

TEST_CASE("the header errors", "[team]") {
    const auto error_of = [](const Bytes& bytes) { return read_failure(bytes).error; };
    CHECK(error_of({}) == TeamFileError::TRUNCATED_HEADER);
    CHECK(error_of({'X'}) == TeamFileError::TRUNCATED_HEADER);  // the descrambler needs two bytes
    CHECK(error_of({'W', 'G', 'T', 0, 4, 0, 0, 0, 0, 0}) == TeamFileError::TRUNCATED_HEADER);
    CHECK(error_of({'W', 'X', 'T', 0, 4, 0, 0, 0, 0, 0, 0}) == TeamFileError::SCRAMBLED);
    CHECK(error_of({'X', 'G'}) == TeamFileError::SCRAMBLED);
    CHECK(error_of({'W', 'G', 'X', 0, 4, 0, 0, 0, 0, 0, 0}) == TeamFileError::BAD_MAGIC);
    CHECK(read({'W', 'G', 'T', 0, 4, 0, 0, 0, 0, 0, 0}).file.teams.empty());
}

TEST_CASE("the descrambler undoes an older version's scrambling", "[team]") {
    // From a model of the game's descrambler.
    CHECK(wh::assets::descramble_team_file(Bytes{1, 2, 3, 4, 5, 6, 200, 0x80}, 7) ==
          Bytes{'W', 'G', 0, 0, 0, 63, 10, 248});
    CHECK(wh::assets::descramble_team_file(Bytes{0x10, 0x20}, 0) == Bytes{'W', 'G'});
    // Files that are not scrambled come back as they are.
    CHECK(wh::assets::descramble_team_file(Bytes{'W', 'G', 1, 2}, 5) == Bytes{'W', 'G', 1, 2});
    CHECK(wh::assets::descramble_team_file(Bytes{9}, 5) == Bytes{9});
    // "W" alone is not the magic: the file is descrambled.
    CHECK(wh::assets::descramble_team_file(Bytes{'W', 'X', 3, 4, 200}, 2) == Bytes{'W', 'G', 170, 61, 40});

    const Bytes plain = write(file_of({custom_grave_team()}));

    for (const std::uint8_t seed : {std::uint8_t{0}, std::uint8_t{0x5A}}) {
        const Bytes scrambled = scramble(plain, seed);
        CHECK(read_failure(scrambled).error == TeamFileError::SCRAMBLED);
        const Bytes descrambled = wh::assets::descramble_team_file(scrambled, seed);
        CHECK(descrambled == plain);
        CHECK(read(descrambled).file.teams[0] == custom_grave_team());
    }
}

TEST_CASE("the lobby player byte and the roster grave", "[team]") {
    struct Player {
        std::uint8_t cpu_level;
        std::int8_t player;
    };

    constexpr std::array<Player, 6> PLAYERS{{{0, 0}, {1, -20}, {5, -100}, {6, -120}, {7, 116}, {255, 20}}};
    Team team;

    for (const Player& expected : PLAYERS) {
        team.cpu_level = expected.cpu_level;
        CHECK(team.lobby_player() == expected.player);
    }

    team.grave = -1;
    CHECK(team.roster_grave() == 0);
    team.grave = 5;
    CHECK(team.roster_grave() == 6);
}

TEST_CASE("team weapons, statistics and the values the editor can make", "[team]") {
    Team team = sample_team();
    CHECK(team.weapon() == TeamWeapon::HOLY_GRENADE);
    CHECK(team.statistic(TeamStatistic::GAMES_LOST).multiplayer == 1);
    CHECK(team.statistic(TeamStatistic::KILLED).deathmatch == 104);
    CHECK(wh::assets::check_team(team).empty());
    CHECK(wh::assets::check_team(custom_grave_team()).empty());

    team.team_weapon = static_cast<TeamWeapon>(8);  // past the eight team weapons
    CHECK_FALSE(team.weapon().has_value());
    team.cpu_level = 6;
    team.grave = 6;
    team.missions[3].medal = static_cast<Medal>(4);  // past GOLD
    team.training_medals[0] = -1;
    CHECK(wh::assets::check_team(team) == std::vector{TeamIssue::CPU_LEVEL_OUT_OF_RANGE, TeamIssue::GRAVE_OUT_OF_RANGE,
                                                      TeamIssue::TEAM_WEAPON_OUT_OF_RANGE,
                                                      TeamIssue::MISSION_MEDAL_OUT_OF_RANGE,
                                                      TeamIssue::TRAINING_MEDAL_OUT_OF_RANGE});
    team.grave = -2;
    CHECK(wh::assets::check_team(team)[1] == TeamIssue::GRAVE_OUT_OF_RANGE);
}

TEST_CASE("names stop at the first NUL and keep the editor's stale bytes", "[team]") {
    wh::assets::TeamName name{'R', 'A', 'X', 0, 'i', 'e', 'l', 'd'};
    CHECK(wh::assets::team_text(name) == "RAX");
    name.fill('a');
    CHECK(wh::assets::team_text(name) == std::string(16, 'a'));  // byte 16 is always NUL to WA.exe
    wh::assets::TeamPath path{};
    path.fill('b');
    CHECK(wh::assets::team_text(path) == std::string(32, 'b'));
    CHECK(wh::assets::team_text(wh::assets::make_team_name("A name of over sixteen")) == "A name of over s");
    CHECK(wh::assets::make_team_path("x")[1] == 0);
    CHECK(wh::assets::team_text(wh::assets::make_team_path("x")) == "x");

    TeamFile file = file_of({sample_team()});
    file.teams[0].name = name;
    CHECK(read(write(file)).file.teams[0].name == name);
}

TEST_CASE("more than 32 teams are not written", "[team]") {
    CHECK(wh::assets::write_team_file(file_of(std::vector<Team>(33))).error() ==
          wh::assets::TeamWriteError::TOO_MANY_TEAMS);
    CHECK(wh::assets::write_team_file(file_of(std::vector<Team>(32))).has_value());
}

TEST_CASE("a flag BMP becomes a top-row-first picture with an R, G, B, 0 palette", "[team]") {
    const auto loaded = wh::assets::read_flag_picture(bmp(20, 17));
    REQUIRE(loaded.has_value());
    CHECK_FALSE(loaded->short_colour_table);
    CHECK(loaded->picture.palette[0] == TeamPaletteEntry{Rgb{0, 255, 7}, 0});
    CHECK(loaded->picture.palette[200] == TeamPaletteEntry{Rgb{200, 55, 7}, 0});

    for (std::size_t y = 0; y < FlagPicture::HEIGHT; ++y) {
        for (std::size_t x = 0; x < FlagPicture::WIDTH; ++x) {
            CHECK(loaded->picture.pixels[y * FlagPicture::WIDTH + x] == x + y);
        }
    }
}

TEST_CASE("a pixel becomes the first colour-table entry of its colour, as LoadImageA gives it", "[team]") {
    // bmp()'s entry i is (i, 255 - i, 7) in red, green, blue; entry 5 becomes entry 3's colour.
    Bytes twice = bmp(20, 17);
    constexpr std::size_t ENTRY_5 = 54 + (std::size_t{5} * 4);
    twice[ENTRY_5] = 7;
    twice[ENTRY_5 + 1] = 252;
    twice[ENTRY_5 + 2] = 3;
    const auto plain = wh::assets::read_flag_picture(bmp(20, 17));
    const auto collapsed = wh::assets::read_flag_picture(twice);
    REQUIRE(plain.has_value());
    REQUIRE(collapsed.has_value());
    const auto count = [](const auto& pixels, std::uint8_t value) { return std::ranges::count(pixels, value); };
    CHECK(count(collapsed->picture.pixels, 5) == 0);
    CHECK(count(collapsed->picture.pixels, 3) == count(plain->picture.pixels, 3) + count(plain->picture.pixels, 5));
    // The record's palette is still the file's, entry 5 included.
    CHECK(collapsed->picture.palette[5].colour == wh::assets::Rgb{3, 252, 7});

    Bytes past = bmp(20, 17, 200);
    past.back() = 200;
    CHECK(wh::assets::read_flag_picture(past).error() == TeamPictureError::PIXEL_PAST_COLOUR_TABLE);
}

TEST_CASE("a grave with a 255-colour table takes its last colour from the first pixels", "[team]") {
    const Bytes file = bmp(24, 32, 255);
    const auto loaded = wh::assets::read_grave_picture(file);
    REQUIRE(loaded.has_value());
    CHECK(loaded->short_colour_table);
    CHECK(loaded->picture.palette[254] == TeamPaletteEntry{Rgb{254, 1, 7}, 0});
    // The file's first pixel row is the picture's bottom row: 31, 32, 33, 34 as B, G, R, x.
    CHECK(loaded->picture.palette[255] == TeamPaletteEntry{Rgb{33, 32, 31}, 0});
    CHECK(loaded->picture.pixels[0] == 0);
    CHECK(loaded->picture.pixels[GravePicture::WIDTH * 31] == 31);
}

TEST_CASE("BMPs WA.exe would read wrongly are refused by name", "[team]") {
    const auto error_of = [](const Bytes& file) {
        const auto loaded = wh::assets::read_flag_picture(file);
        REQUIRE_FALSE(loaded.has_value());
        return loaded.error();
    };
    const Bytes good = bmp(20, 17);
    CHECK(error_of(Bytes(good.begin(), good.begin() + 53)) == TeamPictureError::NOT_BMP);
    Bytes changed = good;
    changed[0] = 'X';
    CHECK(error_of(changed) == TeamPictureError::NOT_BMP);
    changed = good;
    changed[1] = 'X';  // "BX"
    CHECK(error_of(changed) == TeamPictureError::NOT_BMP);
    changed = good;
    changed[14] = 108;  // BITMAPV4HEADER
    CHECK(error_of(changed) == TeamPictureError::UNSUPPORTED_HEADER);
    changed = good;
    changed[26] = 2;  // planes
    CHECK(error_of(changed) == TeamPictureError::UNSUPPORTED_HEADER);
    changed = good;
    changed[10] = 0x3A;  // pixels at 1082, not right after the table
    CHECK(error_of(changed) == TeamPictureError::UNSUPPORTED_HEADER);
    changed = good;
    changed[46] = 1;  // 257 colours
    changed[47] = 1;
    CHECK(error_of(changed) == TeamPictureError::UNSUPPORTED_HEADER);
    changed = good;
    changed[30] = 1;  // BI_RLE8
    CHECK(error_of(changed) == TeamPictureError::COMPRESSED);
    changed = good;
    changed[28] = 4;
    CHECK(error_of(changed) == TeamPictureError::BIT_DEPTH);
    CHECK(error_of(bmp(20, -17)) == TeamPictureError::TOP_DOWN);
    CHECK(error_of(bmp(24, 17)) == TeamPictureError::SIZE_MISMATCH);  // WA.exe accepts one matching side
    CHECK(error_of(bmp(20, 16)) == TeamPictureError::SIZE_MISMATCH);
    CHECK(error_of(bmp(24, 32)) == TeamPictureError::SIZE_MISMATCH);
    CHECK(wh::assets::read_grave_picture(bmp(20, 17)).error() == TeamPictureError::SIZE_MISMATCH);
    const Bytes few = bmp(20, 17, 2);  // 54 + 8 + 340 bytes: under 1078
    CHECK(error_of(few) == TeamPictureError::TRUNCATED_COLOUR_TABLE);
    CHECK(error_of(Bytes(good.begin(), good.end() - 1)) == TeamPictureError::TRUNCATED_PIXELS);
}

TEST_CASE("a picture read from a BMP round-trips through a team record", "[team]") {
    Team team = custom_grave_team();
    team.flag = wh::assets::read_flag_picture(bmp(20, 17))->picture;
    team.custom_grave.value().picture = wh::assets::read_grave_picture(bmp(24, 32))->picture;
    CHECK(read(write(file_of({team}))).file.teams[0] == team);
}

namespace {

// The loader's reads: each one's length and where it lands in the team's
// loaded record, file order. The custom grave's three come only when the grave is
// negative.
struct LoadedRead {
    std::size_t size;
    std::size_t at;
};

constexpr std::array<LoadedRead, 9> READS_BEFORE_GRAVE{
    {{17, 1}, {136, 18}, {1, 154}, {32, 155}, {1, 188}, {32, 189}, {1, 222}, {1, 223}, {0, 0}}};
constexpr std::array<LoadedRead, 3> CUSTOM_GRAVE_READS{{{32, 224}, {1024, 257}, {768, 1281}}};
constexpr std::array<LoadedRead, 16> READS_AFTER_GRAVE{{{1, 2049},
                                                        {8, 2052},
                                                        {8, 2064},
                                                        {8, 2076},
                                                        {8, 2088},
                                                        {8, 2100},
                                                        {264, 2112},
                                                        {32, 2376},
                                                        {1, 2409},
                                                        {1024, 2410},
                                                        {340, 3434},
                                                        {1, 3774},
                                                        {64, 3776},
                                                        {16, 3840},
                                                        {28, 0},
                                                        {0, 0}}};

// The record the loader makes of a file holding `team`, read as it reads,
// with its zeros and in-use byte.
std::array<std::uint8_t, wh::assets::LOADED_TEAM_SIZE> loaded(const Team& team) {
    const Bytes file = write(file_of({team}));
    std::array<std::uint8_t, wh::assets::LOADED_TEAM_SIZE> bytes{};
    std::size_t from = HEADER_SIZE;
    const auto read = [&](const LoadedRead& step, bool kept) {
        if (kept) {
            std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(from), step.size,
                        bytes.begin() + static_cast<std::ptrdiff_t>(step.at));
        }

        from += step.size;
    };

    for (const LoadedRead& step : READS_BEFORE_GRAVE) {
        read(step, true);
    }

    if (team.grave < 0) {
        for (const LoadedRead& step : CUSTOM_GRAVE_READS) {
            read(step, true);
        }
    }

    for (const LoadedRead& step : READS_AFTER_GRAVE) {
        read(step, step.at != 0);
    }

    REQUIRE(from == file.size());
    constexpr std::array<std::size_t, 13> ZEROS{17, 34, 51, 68, 85, 102, 119, 136, 153, 187, 221, 256, 2408};

    for (const std::size_t zero : ZEROS) {
        bytes.at(zero) = 0;
    }

    bytes[0] = 1;
    return bytes;
}

}  // namespace

TEST_CASE("a team in the layout of the player's store", "[team]") {
    CHECK(wh::assets::loaded_team(sample_team()) == loaded(sample_team()));
    CHECK(wh::assets::loaded_team(custom_grave_team()) == loaded(custom_grave_team()));

    // Full-length names and paths lose their last byte to the zero after
    // them; a negative grave without a picture keeps zeros.
    Team long_fields = sample_team();
    long_fields.name.fill('n');
    long_fields.worm_names[7].fill('w');
    long_fields.speech_bank.fill('s');
    long_fields.flag_file.fill('f');
    CHECK(wh::assets::loaded_team(long_fields) == loaded(long_fields));
    const auto bytes = wh::assets::loaded_team(long_fields);
    CHECK(bytes[16] == 'n');
    CHECK(bytes[17] == 0);
    CHECK(bytes[187] == 0);

    Team bare_grave = sample_team();
    bare_grave.grave = -1;
    bare_grave.custom_grave.reset();
    CHECK(wh::assets::loaded_team(bare_grave) == loaded(bare_grave));
}

TEST_CASE("a loaded team keeps the custom grave it had on one of the game's graves", "[team]") {
    // The editor writes a custom grave's name and picture only for a grave
    // below zero, so the record keeps the old ones on another.
    const Team own = custom_grave_team();
    Team kept = own;
    kept.grave = 2;
    const auto with_own = wh::assets::loaded_team(own);
    const auto with_kept = wh::assets::loaded_team(kept);
    std::size_t differing = 0;
    for (std::size_t at = 0; at < with_own.size(); ++at) {
        differing += with_own.at(at) != with_kept.at(at) ? 1U : 0U;
    }

    // Only the grave byte differs.
    CHECK(differing == 1);
    Team none = kept;
    none.custom_grave.reset();
    CHECK(wh::assets::loaded_team(none) != with_kept);
}
