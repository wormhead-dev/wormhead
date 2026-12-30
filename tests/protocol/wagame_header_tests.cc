// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wagame's header reader (wagame_header.hh): the 85 header-chunk
// vectors (tests/protocol/dataset/wagame_header_vectors.txt), each with the
// result WA.exe gives it (every vector was run there); every replay of the
// replay dataset (WH_REPLAYS_DIR) against its manifest; headers built by hand;
// and write_header's refusals.
#include <wh/protocol/wagame_header.hh>

#include <support/bytes_text.hh>
#include <support/datasets.hh>
#include <support/header_mutations.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wagame = wh::protocol::wagame;
using wagame::BodyKind;
using wagame::EventCode;
using wagame::HeaderError;
using wagame::HeaderWriteError;
using wh::protocol::test::Bytes;
using wh::protocol::test::hex;
using wh::protocol::test::load;
using wh::protocol::test::parse_number;

#ifndef WH_PROTOCOL_DATASET_DIR
#error "WH_PROTOCOL_DATASET_DIR must name the tests/protocol/dataset directory"
#endif
namespace {

Bytes text(std::string_view characters) {
    Bytes bytes;

    for (const char character : characters) {
        bytes.push_back(static_cast<std::uint8_t>(character));
    }

    return bytes;
}

template <std::size_t Max>
wagame::CountedString<Max> counted(std::string_view characters) {
    return {text(characters)};
}

struct Vector {
    std::string name;
    std::uint16_t container_format = 0;
    std::int32_t result = 0;  // WA.exe's: 0 accepted, -2 or -3 refused
    Bytes chunk;
};

// Name, container format, WA.exe's result and the chunk, tab-separated.
std::vector<Vector> load_vectors() {
    std::ifstream in(std::string(WH_PROTOCOL_DATASET_DIR) + "/wagame_header_vectors.txt");
    std::vector<Vector> vectors;
    for (std::string line; std::getline(in, line);) {
        std::vector<std::string_view> fields;

        for (const auto field : std::views::split(std::string_view(line), '\t')) {
            fields.emplace_back(field.begin(), field.end());
        }

        REQUIRE(fields.size() == 4);
        vectors.push_back({.name = std::string(fields[0]),
                           .container_format = parse_number<std::uint16_t>(fields[1]),
                           .result = parse_number<std::int32_t>(fields[2]),
                           .chunk = hex(fields[3])});
    }

    return vectors;
}

const std::vector<Vector>& vectors() {
    static const std::vector<Vector> LOADED = load_vectors();
    return LOADED;
}

// Vector n of the spec (counted from 1), parsed.
wagame::Header parsed(std::size_t number) {
    const Vector& vector = vectors().at(number - 1);
    auto header = wagame::parse_header(vector.chunk, vector.container_format);
    REQUIRE(header.has_value());
    return std::move(header).value();
}

// What each refused vector fails with (the spec's section 14).
const std::map<int, HeaderError> REFUSALS{
    {26, HeaderError::BAD_SCHEME_MAGIC},
    {27, HeaderError::UNKNOWN_SCHEME_VERSION},
    {28, HeaderError::UNKNOWN_SCHEME_VERSION},
    {29, HeaderError::SCHEME_LENGTH_MISMATCH},
    {30, HeaderError::SCHEME_LENGTH_MISMATCH},
    {31, HeaderError::EXTENDED_SCHEME_BEFORE_FORMAT_20},
    {32, HeaderError::EXTENDED_SCHEME_TOO_SHORT},
    {33, HeaderError::EXTENDED_SCHEME_TOO_LONG},
    {34, HeaderError::EXTENDED_OPTIONS_INVALID},
    {35, HeaderError::EXTENDED_OPTIONS_INVALID},
    {36, HeaderError::STRING_TOO_LONG},
    {37, HeaderError::STRING_TOO_LONG},
    {38, HeaderError::STRING_TOO_LONG},
    {39, HeaderError::STRING_TOO_LONG},
    {40, HeaderError::TOO_FEW_PLAYERS_FOR_PEERS},
    {41, HeaderError::FIRST_PLAYER_SLOT_EMPTY},
    {42, HeaderError::LOCAL_SLOT_NOT_PRESENT},
    {43, HeaderError::LOCAL_SLOT_NOT_PRESENT},
    {44, HeaderError::FIRST_PLAYER_SLOT_EMPTY},
    {45, HeaderError::TEAM_PLAYER_OUT_OF_RANGE},
    {46, HeaderError::TEAM_PLAYER_OUT_OF_RANGE},
    {47, HeaderError::TEAM_ALLIANCE_OUT_OF_RANGE},
    {48, HeaderError::TEAM_ALLIANCE_OUT_OF_RANGE},
    {49, HeaderError::WORM_COUNT_OUT_OF_RANGE},
    {50, HeaderError::WORM_COUNT_OUT_OF_RANGE},
    {51, HeaderError::WORM_COUNT_OUT_OF_RANGE},
    {52, HeaderError::STRING_TOO_LONG},
    {53, HeaderError::STRING_TOO_LONG},
    {54, HeaderError::NO_TEAMS},
    {55, HeaderError::LEAD_ALLIANCE_OUT_OF_RANGE},
    {56, HeaderError::FIRST_TEAM_OUT_OF_RANGE},
    {57, HeaderError::WORM_SELECT_OUT_OF_RANGE},
    {58, HeaderError::TRUNCATED},
    {59, HeaderError::TRUNCATED},
    {60, HeaderError::TRUNCATED},
    {61, HeaderError::MISSION_NAME_COUNT_OUT_OF_RANGE},
    {62, HeaderError::MISSION_FIXED_WEAPON_OUT_OF_RANGE},
    {63, HeaderError::MISSION_EVENT_COUNT_OUT_OF_RANGE},
    {64, HeaderError::STRING_TOO_LONG},
    {65, HeaderError::TRUNCATED},
    // Two failures in one chunk: the first WA.exe throws.
    {78, HeaderError::BAD_SCHEME_MAGIC},
    {79, HeaderError::BAD_SCHEME_MAGIC},
    {80, HeaderError::EXTENDED_SCHEME_TOO_LONG},
    {81, HeaderError::EXTENDED_SCHEME_BEFORE_FORMAT_20},
    {82, HeaderError::TOO_FEW_PLAYERS_FOR_PEERS},
    {83, HeaderError::TEAM_PLAYER_OUT_OF_RANGE},
    {84, HeaderError::STRING_TOO_LONG},
    {85, HeaderError::LEAD_ALLIANCE_OUT_OF_RANGE},
};

Bytes written(const wagame::Header& header) {
    auto bytes = wagame::write_header(header);
    REQUIRE(bytes.has_value());
    return std::move(bytes).value();
}

// write_header gives the chunk back, and reading that again gives the same header.
void check_round_trip(const wagame::Header& header, std::span<const std::uint8_t> chunk) {
    const Bytes bytes = written(header);
    CHECK(std::ranges::equal(bytes, chunk));
    const auto again = wagame::parse_header(bytes, header.container_format);
    REQUIRE(again.has_value());
    CHECK(again.value() == header);
}

// Written and read again: what a hand-built header turns into.
wagame::Header rewritten(const wagame::Header& header) {
    auto again = wagame::parse_header(written(header), header.container_format);
    REQUIRE(again.has_value());
    return std::move(again).value();
}

// Written and read again by a header WA.exe refuses.
HeaderError refused(const wagame::Header& header) {
    const auto again = wagame::parse_header(written(header), header.container_format);
    REQUIRE_FALSE(again.has_value());
    return again.error();
}

HeaderWriteError write_error(const wagame::Header& header) {
    const auto bytes = wagame::write_header(header);
    REQUIRE_FALSE(bytes.has_value());
    return bytes.error();
}

std::size_t present_teams(const wagame::Header& header) {
    return static_cast<std::size_t>(
        std::ranges::count_if(header.teams, [](const auto& team) { return team.has_value(); }));
}

wagame::MatchSetup& match_of(wagame::Header& header) { return std::get<wagame::MatchSetup>(header.setup); }

const wagame::MatchSetup& match_of(const wagame::Header& header) { return std::get<wagame::MatchSetup>(header.setup); }

wagame::MissionSetup& mission_of(wagame::Header& header) { return std::get<wagame::MissionSetup>(header.setup); }

const wagame::MissionSetup& mission_of(const wagame::Header& header) {
    return std::get<wagame::MissionSetup>(header.setup);
}

struct ReplayFile {
    std::string name;
    std::uint16_t container_format = 0;
    Bytes header;
};

std::vector<ReplayFile> replays_in(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> paths;

    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() == ".WAgame") {
            paths.push_back(entry.path());
        }
    }

    std::ranges::sort(paths);
    std::vector<ReplayFile> replays;

    for (const auto& path : paths) {
        const auto file = wagame::parse(load(path));
        INFO(path.string());
        REQUIRE(file.has_value());
        replays.push_back({path.filename().string(), file->container_format, file->header});
    }

    return replays;
}

const std::vector<ReplayFile>& dataset_replays() {
    static const std::vector<ReplayFile> REPLAYS = replays_in(wh::testing::replays());
    return REPLAYS;
}

// One manifest line's value for a key: a string's text, or a number or null as written.
std::string_view manifest_value(std::string_view line, std::string_view key) {
    const std::string quoted = "\"" + std::string(key) + "\": ";
    const auto at = line.find(quoted);
    if (at == std::string_view::npos) {
        return {};
    }

    std::string_view rest = line.substr(at + quoted.size());
    if (rest.starts_with('"')) {
        rest.remove_prefix(1);
        return rest.substr(0, rest.find('"'));
    }

    return rest.substr(0, rest.find_first_of(",}"));
}

std::int32_t manifest_number(std::string_view written) { return parse_number<std::int32_t>(written); }

std::size_t index_of(wagame::SchemeVersion version) { return std::to_underlying(version); }

bool all_spawns(const wagame::MissionState& state) {
    return std::ranges::all_of(state.teams, [](const wagame::MissionTeam& team) {
        return std::ranges::all_of(team.worms, [](const wagame::MissionWorm& worm) { return worm.spawn.has_value(); });
    });
}

}  // namespace

TEST_CASE("every header vector gives WA.exe's result", "[wagame_header]") {
    REQUIRE(vectors().size() == 85);
    std::size_t accepted = 0;

    for (std::size_t number = 1; number <= vectors().size(); ++number) {
        const Vector& vector = vectors()[number - 1];
        INFO(number << ": " << vector.name);
        const auto header = wagame::parse_header(vector.chunk, vector.container_format);

        if (vector.result == 0) {
            REQUIRE(header.has_value());
            CHECK(header.value().container_format == vector.container_format);
            check_round_trip(header.value(), vector.chunk);
            ++accepted;
        } else {
            REQUIRE_FALSE(header.has_value());
            CHECK(header.error() == REFUSALS.at(static_cast<int>(number)));
            CHECK(wagame::original_result(header.error()) == vector.result);
        }
    }

    CHECK(accepted == 37);
}

TEST_CASE("a front-end match header decodes field by field", "[wagame_header]") {
    const wagame::Header header = parsed(1);
    CHECK(header.prefix.kind == BodyKind::MATCH);
    CHECK(header.prefix.format_version == 20);
    const auto& match = match_of(header);
    CHECK(match.scheme.builtin == std::int8_t{-1});
    CHECK(match.scheme.version == wagame::SchemeVersion::V1);
    CHECK(match.scheme.data == Bytes(0xD8, 0));
    CHECK(match.seed == 0x12345678);
    CHECK(match.blood_level_default == 4);
    CHECK(match.rope_pushes_worm_default == 5);
    CHECK(match.local_name == counted<40>("Host"));
    CHECK(match.local_slot == std::uint8_t{0});
    CHECK(std::ranges::none_of(match.players, [](const auto& player) { return player.has_value(); }));
    REQUIRE(header.build_stamp.has_value());
    CHECK(header.build_stamp.value().key == 0xEF5B5835);
    CHECK(header.build_stamp.value().build() == 0x47C);  // 3.8.1
    CHECK(header.build_stamp.value().exe_stamp == 0x730EC85E);
    REQUIRE(header.teams[0].has_value());
    const wagame::TeamSlot& team = header.teams[0].value();
    CHECK(team.marker == 1);
    CHECK(team.player == 0);
    CHECK(team.alliance == 0);
    CHECK(team.name == wagame::Name{counted<16>("Red")});

    for (std::size_t worm = 0; worm < team.worm_names.size(); ++worm) {
        CHECK(team.worm_names[worm] == wagame::Name{counted<16>(std::string(1, static_cast<char>('A' + worm)))});
    }

    CHECK(team.speech_from_data_root == 1);
    CHECK(team.speech_bank == counted<64>("English"));
    CHECK(team.fanfare_built_in == std::uint8_t{0});
    CHECK(team.fanfare.bytes.empty());
    CHECK(team.worm_count == 1);
    CHECK(team.handicap == 0);
    CHECK(team.store_index == -1);
    CHECK(team.gravestone == -1);
    CHECK(present_teams(header) == 1);
    CHECK(match.alliances.earlier_games == 0);
    CHECK_FALSE(match.alliances.order.has_value());
    CHECK(header.trailing.empty());

    CHECK(parsed(2).trailing == Bytes{0xde, 0xad, 0xbe, 0xef});
    CHECK(match_of(parsed(7)).scheme.builtin == std::int8_t{4});
}

TEST_CASE("players, the local slot and network peers", "[wagame_header]") {
    const wagame::Header header = parsed(3);
    CHECK(header.prefix.peers == 1);
    const auto& match = match_of(header);
    CHECK(match.local_slot == std::uint8_t{1});
    REQUIRE(match.players[0].has_value());
    REQUIRE(match.players[1].has_value());
    CHECK(match.players[0].value().name == counted<16>("Host"));
    CHECK(match.players[1].value().name == counted<16>("Guest"));
    CHECK(std::ranges::count_if(match.players, [](const auto& player) { return player.has_value(); }) == 2);

    // Below header format 9 there is no local slot, and slot 0 is enough.
    const wagame::Header format6 = parsed(16);
    const auto& old = match_of(format6);
    CHECK_FALSE(old.local_slot.has_value());
    REQUIRE(old.players[0].has_value());
    CHECK(old.players[0].value().name == counted<16>("Host"));
}

TEST_CASE("the three scheme versions", "[wagame_header]") {
    CHECK(match_of(parsed(4)).scheme.version == wagame::SchemeVersion::V2);
    CHECK(match_of(parsed(4)).scheme.data.size() == 0x124);
    CHECK(match_of(parsed(5)).scheme.version == wagame::SchemeVersion::V3);
    CHECK(match_of(parsed(5)).scheme.data.size() == 0x125);
    const wagame::Header all_extended = parsed(6);
    const auto& full = match_of(all_extended).scheme;
    CHECK(full.version == wagame::SchemeVersion::V3);
    REQUIRE(full.data.size() == 0x192);
    CHECK(full.data[0x124 + 0x6A] == 7);
    CHECK(match_of(parsed(25)).scheme.version == wagame::SchemeVersion::V2);
}

TEST_CASE("the alliance order, stockpiling and worm select", "[wagame_header]") {
    const wagame::Header two = parsed(8);
    CHECK(present_teams(two) == 2);
    REQUIRE(two.teams[1].has_value());
    CHECK(two.teams[1].value().name == wagame::Name{counted<16>("Blue")});
    CHECK(two.teams[1].value().alliance == 3);
    const auto& alliances = match_of(two).alliances;
    CHECK(alliances.earlier_games == 1);
    REQUIRE(alliances.order.has_value());
    CHECK(alliances.order.value().lead == 1);
    REQUIRE(alliances.order.value().alliances.size() == 2);  // alliances 0 and 3, in order of appearance
    CHECK(alliances.order.value().alliances[0].first_team == 0);
    CHECK(alliances.order.value().alliances[1].first_team == 1);
    CHECK_FALSE(alliances.order.value().alliances[0].stock.has_value());
    CHECK_FALSE(alliances.order.value().worm_select.has_value());
    CHECK(match_of(parsed(9)).alliances.earlier_games == 0xFFFF);
    CHECK(match_of(parsed(9)).alliances.order == alliances.order);

    const wagame::Header with_row = parsed(10);
    const auto& stocked = match_of(with_row).alliances.order;
    REQUIRE(stocked.has_value());
    REQUIRE(stocked.value().alliances.size() == 1);
    const auto& stock = stocked.value().alliances[0].stock;
    REQUIRE(stock.has_value());
    CHECK(stock.value().marker == 1);
    REQUIRE(stock.value().weapons.has_value());
    CHECK(stock.value().weapons.value().front() == 0x00);
    CHECK(stock.value().weapons.value().back() == 0x8D);
    const wagame::Header without_row = parsed(11);
    const auto& empty = match_of(without_row).alliances.order;
    REQUIRE(empty.has_value());
    REQUIRE(empty.value().alliances[0].stock.has_value());
    CHECK(empty.value().alliances[0].stock.value().marker == 0);
    CHECK_FALSE(empty.value().alliances[0].stock.value().weapons.has_value());

    CHECK(match_of(parsed(12)).alliances.order.value().worm_select == std::uint8_t{1});
}

TEST_CASE("names below logic version 10 are 17 raw bytes", "[wagame_header]") {
    for (const std::size_t number : std::to_array<std::size_t>({12, 13})) {
        const wagame::Header header = parsed(number);
        REQUIRE(header.teams[0].has_value());
        wagame::RawName red{};
        std::ranges::copy(text("Red"), red.begin());
        CHECK(header.teams[0].value().name == wagame::Name{red});
        wagame::RawName worm{};
        worm[0] = 'H';
        CHECK(header.teams[0].value().worm_names[7] == wagame::Name{worm});
    }
}

TEST_CASE("older header formats leave fields out", "[wagame_header]") {
    for (const std::size_t number : std::to_array<std::size_t>({14, 24})) {
        const wagame::Header header = parsed(number);
        CHECK(header.prefix.format_version == 12);
        CHECK(match_of(header).scheme.builtin == std::int8_t{-1});
        CHECK_FALSE(header.build_stamp.has_value());
        REQUIRE(header.teams[0].has_value());
        CHECK_FALSE(header.teams[0].value().fanfare_built_in.has_value());
    }

    const wagame::Header format9 = parsed(15);
    CHECK(format9.prefix.times.size() == 1);
    CHECK(match_of(format9).local_slot == std::uint8_t{0});
    CHECK_FALSE(match_of(parsed(17)).scheme.builtin.has_value());  // format 2: kept from before the load
}

TEST_CASE("a mission header decodes field by field", "[wagame_header]") {
    const wagame::Header header = parsed(18);
    CHECK(header.prefix.kind == BodyKind::MISSION);
    const auto& mission = mission_of(header);
    CHECK(mission.winning_condition == std::int8_t{-1});
    CHECK(mission.seed == 0x12345678);
    CHECK(mission.player_names == std::vector{counted<16>("Host")});
    const wagame::MissionState& state = mission.state;
    const wagame::MissionWorm& first = state.teams[0].worms[0];
    CHECK(first.initial_health == 100);
    CHECK(first.has_spawn == 1);
    CHECK(first.spawn == wagame::SpawnPoint{.x = 1000, .y = 500});
    CHECK_FALSE(state.teams[0].worms[1].spawn.has_value());
    CHECK(state.teams[5].worms[7].initial_health == 100);
    CHECK(state.alliances.size() == 1);
    REQUIRE(state.events.size() == 2);
    CHECK(state.events[0].turn == 7);
    CHECK(state.events[0].event.code == EventCode::PLACE_MINE);
    CHECK(std::get<wagame::PlaceObject>(state.events[0].event.payload) ==
          wagame::PlaceObject{.x = 10, .y = 20, .on_ground = 1});
    CHECK(state.events[1].event.code == EventCode::SHOW_TEXT);
    CHECK(std::get<wagame::ShowText>(state.events[1].event.payload).text == counted<127>("hi"));
    REQUIRE(state.sequence.size() == 7);
    const std::array<std::uint8_t, 7> codes{3, 4, 5, 14, 0, 6, 20};
    for (std::size_t index = 0; index < codes.size(); ++index) {
        CHECK(std::to_underlying(state.sequence[index].code) == codes[index]);
    }

    const auto& crate = std::get<wagame::PlaceWeaponCrate>(state.sequence[0].payload);
    CHECK(crate == wagame::PlaceWeaponCrate{.bonus_points = 1,
                                            .bonus_turn_extension = 2,
                                            .x = 3,
                                            .y = 4,
                                            .contents = 5,
                                            .ammo = 6,
                                            .on_ground = 7,
                                            .marked = 8,
                                            .vital = 9});
    CHECK(std::get<wagame::PlaceHealthCrate>(state.sequence[1].payload).health == 5);
    const auto& target = std::get<wagame::PlaceTarget>(state.sequence[2].payload);
    CHECK(target.target_type == 5);
    CHECK(target.fall_speed == 6);
    CHECK(target.unknown_1 == 7);
    CHECK(target.vital == 10);
    CHECK(std::get<wagame::TurnNumber>(state.sequence[3].payload).turn == 0xAABBCCDD);
    CHECK(std::holds_alternative<std::monostate>(state.sequence[6].payload));
    CHECK(state.value_byte == -1);
    CHECK(state.value_word == 1000);
    CHECK(state.percent == 50);
    CHECK_FALSE(state.build_byte.has_value());
    // The reserved block WA.exe skips unread stays behind as trailing bytes.
    CHECK(header.trailing == Bytes(wagame::mission_reserved_size(500), 0));
    CHECK(parsed(19).trailing.empty());

    CHECK(all_spawns(mission_of(parsed(20)).state));
    CHECK(mission_of(parsed(21)).state.build_byte == std::uint8_t{0});
    CHECK(parsed(22).prefix.kind == BodyKind::MISSION_CONDITION_1_OR_3);
    CHECK(mission_of(parsed(22)).winning_condition == std::int8_t{1});
    const wagame::Header format12 = parsed(23);
    CHECK_FALSE(mission_of(format12).winning_condition.has_value());
    CHECK_FALSE(format12.build_stamp.has_value());
}

TEST_CASE("the vectors at the edges of WA.exe's ranges read", "[wagame_header]") {
    CHECK(parsed(66).teams[0].value().player == -100);
    CHECK(parsed(67).teams[0].value().player == 12);
    CHECK(mission_of(parsed(68)).player_names.size() == 13);
    const wagame::MissionState full = mission_of(parsed(69)).state;
    CHECK(full.events.size() == 0x80);
    CHECK(full.events.back().turn == 0x7F);
    CHECK(full.sequence.size() == 0x80);
    CHECK(mission_of(parsed(70)).state.teams[2].worms[0].fixed_weapon == 70);

    // The worm-select byte is read for logic versions -1 to 1 only.
    for (const std::size_t number : std::to_array<std::size_t>({71, 74})) {
        const wagame::Header header = parsed(number);
        CHECK_FALSE(match_of(header).alliances.order.value().worm_select.has_value());
        CHECK(header.trailing == Bytes{2});
    }

    CHECK(match_of(parsed(72)).alliances.order.value().worm_select == std::uint8_t{1});
    CHECK(match_of(parsed(73)).alliances.order.value().worm_select == std::uint8_t{0});

    // Builds 0x8B, 0x8F and 0x91: only 0x8F reads the settings byte, none every spawn point.
    for (const std::size_t number : std::to_array<std::size_t>({75, 76, 77})) {
        const wagame::Header header = parsed(number);
        const auto& state = mission_of(header).state;
        CHECK(state.build_byte.has_value() == (number == 76));
        CHECK_FALSE(all_spawns(state));
        CHECK(state.teams[0].worms[0].spawn.has_value());
    }
}

namespace {

// Every cut of each accepted vector numbered `first` to `last` before its
// last field is truncated, and every cut past it is accepted.
void check_cuts(std::size_t first, std::size_t last) {
    for (std::size_t number = first; number <= std::min(last, vectors().size()); ++number) {
        const Vector& vector = vectors()[number - 1];
        if (vector.result != 0) {
            continue;
        }

        INFO(number << ": " << vector.name);
        const std::span<const std::uint8_t> chunk(vector.chunk);
        const std::size_t end = chunk.size() - parsed(number).trailing.size();
        bool all_truncated = true;
        for (std::size_t cut = 0; cut < end; ++cut) {
            const auto header = wagame::parse_header(chunk.first(cut), vector.container_format);
            all_truncated = all_truncated && !header && header.error() == HeaderError::TRUNCATED;
        }

        CHECK(all_truncated);

        // Up to the end WA.exe reads, and every length past it, is accepted.
        for (std::size_t cut = end; cut <= chunk.size(); cut += 5) {
            const auto header = wagame::parse_header(chunk.first(cut), vector.container_format);
            REQUIRE(header.has_value());
            CHECK(header->trailing.size() == cut - end);
        }
    }
}

// Where the tests of the cuts below part the vectors, so that each is quick.
constexpr std::size_t CUTS_SECOND_PART = 18;
constexpr std::size_t CUTS_THIRD_PART = 41;

}  // namespace

TEST_CASE("every cut of an accepted vector before its last field is truncated: vectors 1 to 17", "[wagame_header]") {
    check_cuts(1, CUTS_SECOND_PART - 1);
}

TEST_CASE("every cut of an accepted vector before its last field is truncated: vectors 18 to 40", "[wagame_header]") {
    check_cuts(CUTS_SECOND_PART, CUTS_THIRD_PART - 1);
}

TEST_CASE("every cut of an accepted vector before its last field is truncated: vectors 41 on", "[wagame_header]") {
    // The three tests take every vector.
    REQUIRE(vectors().size() >= CUTS_THIRD_PART);
    check_cuts(CUTS_THIRD_PART, vectors().size());
}

TEST_CASE("the replay dataset's headers read and write back byte for byte", "[wagame_header]") {
    std::map<std::string, std::string, std::less<>> manifest;
    {
        std::ifstream in(wh::testing::replays() / "manifest.jsonl", std::ios::binary);
        for (std::string line; std::getline(in, line);) {
            manifest.emplace(manifest_value(line, "file"), line);
        }
    }

    const std::vector<ReplayFile>& replays = dataset_replays();
    REQUIRE(replays.size() == 574);
    REQUIRE(manifest.size() == 574);
    std::map<int, int> by_teams;
    std::map<int, int> by_earlier_games;
    std::array<std::size_t, 4> by_scheme{};
    std::size_t stockpiling = 0;
    std::size_t stock_rows = 0;
    std::size_t builtin = 0;
    std::size_t without_players = 0;
    std::size_t worm_select = 0;
    std::size_t with_trailing = 0;

    for (const ReplayFile& replay : replays) {
        INFO(replay.name);
        const auto header = wagame::parse_header(replay.header, replay.container_format);
        REQUIRE(header.has_value());
        CHECK(written(header.value()) == replay.header);
        const std::string_view line = manifest.at(replay.name);
        CHECK(std::to_underlying(header->prefix.kind) == manifest_number(manifest_value(line, "header_kind")));
        CHECK(header->prefix.format_version == manifest_number(manifest_value(line, "header_format")));
        CHECK(header->prefix.logic_version == manifest_number(manifest_value(line, "logic_version")));
        ++by_teams[static_cast<int>(present_teams(*header))];

        if (!header->trailing.empty()) {
            ++with_trailing;
        }

        if (const auto* match = std::get_if<wagame::MatchSetup>(&header->setup)) {
            CHECK(index_of(match->scheme.version) ==
                  static_cast<std::size_t>(manifest_number(manifest_value(line, "scheme_version"))));
            ++by_scheme.at(index_of(match->scheme.version));
            ++by_earlier_games[match->alliances.earlier_games];

            if (match->scheme.data[8] != 0) {
                ++stockpiling;
            }

            if (match->scheme.builtin.value_or(-1) >= 0) {
                ++builtin;
            }

            if (std::ranges::none_of(match->players, [](const auto& player) { return player.has_value(); })) {
                ++without_players;
            }

            if (match->alliances.order) {
                if (match->alliances.order.value().worm_select) {
                    ++worm_select;
                }

                for (const auto& entry : match->alliances.order.value().alliances) {
                    if (entry.stock && entry.stock.value().weapons) {
                        ++stock_rows;
                    }
                }
            }
        } else {
            CHECK(manifest_value(line, "scheme_version") == "null");
        }
    }

    CHECK(by_teams == std::map<int, int>{{1, 15}, {2, 469}, {3, 8}, {4, 78}, {5, 2}, {6, 2}});
    CHECK(by_scheme == std::array<std::size_t, 4>{0, 383, 152, 39});
    CHECK(by_earlier_games ==
          std::map<int, int>{{0, 533}, {1, 22}, {2, 7}, {3, 5}, {4, 2}, {5, 1}, {6, 2}, {15, 1}, {33, 1}});
    CHECK(stockpiling == 53);
    CHECK(stock_rows == 13);
    CHECK(builtin == 5);
    CHECK(without_players == 14);
    CHECK(worm_select == 0);
    CHECK(with_trailing == 0);
}

TEST_CASE("replays of the dataset decode to their teams", "[wagame_header]") {
    const auto read = [](const char* name) {
        const auto file = wagame::parse(load(wh::testing::replays() / name));
        REQUIRE(file.has_value());
        auto header = wagame::parse_header(file->header, file->container_format);
        REQUIRE(header.has_value());
        return std::move(header).value();
    };
    const auto team_names = [](const wagame::Header& header) {
        std::vector<wagame::Name> names;

        for (const auto& team : header.teams) {
            if (team) {
                names.push_back(team->name);
            }
        }

        return names;
    };
    const wagame::Header league = read("league-game-10303-1.WAgame");
    CHECK(team_names(league) == std::vector<wagame::Name>{counted<16>("Phantonn"), counted<16>("Half life")});
    CHECK(std::ranges::count_if(match_of(league).players, [](const auto& p) { return p.has_value(); }) == 2);
    CHECK(team_names(read("league-game-52667-1.WAgame")).size() == 4);
    CHECK(match_of(read("league-game-248783-1.WAgame")).scheme.version == wagame::SchemeVersion::V3);
}

TEST_CASE("headers built by hand reach every layout and read back as written", "[wagame_header]") {
    SECTION("an alliance order below header format 12 has no worm-select byte") {
        wagame::Header header = parsed(12);  // logic version 0, scheme byte 9 set
        header.prefix.format_version = 11;
        header.build_stamp.reset();
        header.teams[0].value().fanfare_built_in.reset();
        match_of(header).alliances.order.value().worm_select.reset();
        CHECK(rewritten(header) == header);
    }

    SECTION("the worm-select byte follows scheme byte 9") {
        wagame::Header header = parsed(12);
        auto& match = match_of(header);
        match.scheme.data[9] = 0;
        match.alliances.order.value().worm_select.reset();
        CHECK(rewritten(header) == header);
        match.scheme.data[9] = 2;
        match.alliances.order.value().worm_select = std::uint8_t{0};
        header.prefix.logic_version = -1;
        CHECK(rewritten(header) == header);
    }

    SECTION("a mission below header format 4 reads every worm's spawn point") {
        wagame::Header header = parsed(18);
        header.prefix.format_version = 3;
        header.build_stamp.reset();
        auto& mission = mission_of(header);
        mission.winning_condition.reset();

        for (auto& team : header.teams) {
            if (team) {
                team->fanfare_built_in.reset();
            }
        }

        for (auto& team : mission.state.teams) {
            for (auto& worm : team.worms) {
                worm.spawn = worm.spawn.value_or(wagame::SpawnPoint{.x = -1, .y = 2});
            }
        }

        CHECK(rewritten(header) == header);
    }

    SECTION("mission events of the codes the vectors leave out") {
        wagame::Header header = parsed(18);
        auto& sequence = mission_of(header).state.sequence;
        sequence.push_back(
            {.code = EventCode::PLACE_DRUM, .payload = wagame::PlaceObject{.x = -1, .y = 2, .on_ground = 3}});
        sequence.push_back({.code = EventCode::WAIT_TURN, .payload = wagame::TurnNumber{.turn = 0x12345678}});
        sequence.push_back({.code = EventCode::UNKNOWN_19, .payload = wagame::TurnNumber{.turn = 0xFFFFFFFF}});
        sequence.push_back({.code = static_cast<EventCode>(255), .payload = std::monostate{}});
        mission_of(header).state.events.push_back(
            {.turn = -1, .event = {.code = EventCode::END_ROUND, .payload = std::monostate{}}});
        CHECK(rewritten(header) == header);
    }

    SECTION("strings keep their bytes, a NUL included, and markers keep their value") {
        wagame::Header header = parsed(3);
        auto& match = match_of(header);
        match.local_name.bytes = {'a', 0, 'b'};
        match.players[1].value().marker = 7;
        match.players[1].value().client_info.bytes = Bytes(48, 0x5e);
        match.players[1].value().speech_country = 0x31;
        header.teams[0].value().marker = 0x80;
        header.teams[0].value().handicap = -1;
        header.teams[0].value().gravestone = 3;
        CHECK(rewritten(header) == header);
    }

    SECTION("a header WA.exe would refuse is written as it is") {
        wagame::Header header = parsed(1);
        header.teams[0].value().name = counted<16>("seventeen bytes!!");
        CHECK(refused(header) == HeaderError::STRING_TOO_LONG);
        header = parsed(1);
        match_of(header).local_name.bytes = Bytes(255, 'x');
        CHECK(refused(header) == HeaderError::STRING_TOO_LONG);
        header = parsed(1);
        header.teams[0].value().worm_count = 9;
        CHECK(refused(header) == HeaderError::WORM_COUNT_OUT_OF_RANGE);
        header = parsed(1);
        header.prefix.kind = static_cast<BodyKind>(0);  // refused before the setup, so any setup is written
        CHECK(refused(header) == HeaderError::BODY_KIND_OUT_OF_RANGE);
        header = parsed(18);
        header.prefix.kind = static_cast<BodyKind>(4);  // out of range
        CHECK(refused(header) == HeaderError::BODY_KIND_OUT_OF_RANGE);
        header = parsed(18);
        mission_of(header).player_names.resize(14);
        CHECK(refused(header) == HeaderError::MISSION_NAME_COUNT_OUT_OF_RANGE);
        header = parsed(18);
        mission_of(header).state.sequence.resize(0x81);
        CHECK(refused(header) == HeaderError::MISSION_EVENT_COUNT_OUT_OF_RANGE);
    }

    SECTION("a scheme the reader refuses before its bytes is written as it is") {
        // Header format 20 writes the length, which the reader then refuses.
        wagame::Header header = parsed(8);
        match_of(header).scheme.data.resize(3);  // too short for bytes 8 and 9 as well
        CHECK(refused(header) == HeaderError::SCHEME_LENGTH_MISMATCH);
        header = parsed(25);  // header format 19, scheme version 2
        match_of(header).scheme.version = wagame::SchemeVersion::V3;
        CHECK(refused(header) == HeaderError::EXTENDED_SCHEME_BEFORE_FORMAT_20);
        header = parsed(25);
        match_of(header).scheme.version = static_cast<wagame::SchemeVersion>(7);
        CHECK(refused(header) == HeaderError::UNKNOWN_SCHEME_VERSION);
    }

    SECTION("a team outside the alliances is refused before the alliance entries count") {
        wagame::Header header = parsed(8);
        header.teams[1].value().alliance = 6;
        match_of(header).alliances.order.value().alliances.pop_back();
        CHECK(refused(header) == HeaderError::TEAM_ALLIANCE_OUT_OF_RANGE);
        header.teams[1].value().alliance = -1;
        CHECK(refused(header) == HeaderError::TEAM_ALLIANCE_OUT_OF_RANGE);
    }
}

TEST_CASE("write_header refuses a header the chunk cannot hold as it is", "[wagame_header]") {
    SECTION("the prefix") {
        wagame::Header header = parsed(1);
        header.prefix.times.push_back({0, wagame::TimestampKind::REDUB});
        CHECK(write_error(header) == HeaderWriteError::PREFIX_LAYOUT);
        header = parsed(1);
        ++header.prefix.size;
        CHECK(write_error(header) == HeaderWriteError::PREFIX_SIZE);
    }

    SECTION("a setup of the other kind") {
        wagame::Header header = parsed(1);
        header.prefix.kind = BodyKind::MISSION;
        CHECK(write_error(header) == HeaderWriteError::SETUP_KIND);
        header = parsed(22);
        header.prefix.kind = BodyKind::MATCH;
        CHECK(write_error(header) == HeaderWriteError::SETUP_KIND);
    }

    SECTION("an optional field against the layout") {
        const auto refuses = [](const wagame::Header& header) {
            return write_error(header) == HeaderWriteError::FIELD_LAYOUT;
        };
        wagame::Header header = parsed(1);
        match_of(header).scheme.builtin.reset();
        CHECK(refuses(header));
        header = parsed(17);  // header format 2
        match_of(header).scheme.builtin = std::int8_t{0};
        CHECK(refuses(header));
        header = parsed(1);
        match_of(header).local_slot.reset();
        CHECK(refuses(header));
        header = parsed(1);
        header.build_stamp.reset();
        CHECK(refuses(header));
        header = parsed(1);
        header.teams[0].value().fanfare_built_in.reset();
        CHECK(refuses(header));
        header = parsed(1);
        match_of(header).alliances.order = wagame::AllianceOrder{};
        CHECK(refuses(header));
        header = parsed(8);
        match_of(header).alliances.earlier_games = 0;
        CHECK(refuses(header));
        header = parsed(8);
        match_of(header).alliances.order.value().worm_select = std::uint8_t{0};
        CHECK(refuses(header));
        header = parsed(8);
        match_of(header).alliances.order.value().alliances[0].stock = wagame::StockedWeapons{};
        CHECK(refuses(header));
        header = parsed(10);
        match_of(header).alliances.order.value().alliances[0].stock.value().weapons.reset();
        CHECK(refuses(header));
        header = parsed(23);  // a mission of header format 12
        mission_of(header).winning_condition = std::int8_t{0};
        CHECK(refuses(header));
        header = parsed(18);
        mission_of(header).state.build_byte = std::uint8_t{0};
        CHECK(refuses(header));
        header = parsed(18);
        mission_of(header).state.teams[0].worms[1].spawn = wagame::SpawnPoint{};
        CHECK(refuses(header));
    }

    SECTION("a name in the other form") {
        wagame::Header header = parsed(1);
        header.teams[0].value().name = wagame::RawName{};
        CHECK(write_error(header) == HeaderWriteError::NAME_FORM);
        header = parsed(13);  // logic version 5
        header.teams[0].value().worm_names[3] = counted<16>("x");
        CHECK(write_error(header) == HeaderWriteError::NAME_FORM);
    }

    SECTION("a scheme of the wrong size below header format 20") {
        wagame::Header header = parsed(14);  // header format 12, scheme version 1
        match_of(header).scheme.data.pop_back();
        CHECK(write_error(header) == HeaderWriteError::SCHEME_SIZE);
        header = parsed(25);  // header format 19, scheme version 2
        match_of(header).scheme.data.push_back(0);
        CHECK(write_error(header) == HeaderWriteError::SCHEME_SIZE);
    }

    SECTION("a present slot marked empty") {
        wagame::Header header = parsed(3);
        match_of(header).players[1].value().marker = 0;
        CHECK(write_error(header) == HeaderWriteError::EMPTY_MARKER);
        header = parsed(1);
        header.teams[0].value().marker = 0;
        CHECK(write_error(header) == HeaderWriteError::EMPTY_MARKER);
    }

    SECTION("alliance entries that do not match the teams") {
        wagame::Header header = parsed(8);
        match_of(header).alliances.order.value().alliances.pop_back();
        CHECK(write_error(header) == HeaderWriteError::ALLIANCE_COUNT);
        header = parsed(18);
        mission_of(header).state.alliances.emplace_back();
        CHECK(write_error(header) == HeaderWriteError::ALLIANCE_COUNT);
    }

    SECTION("an event payload its code does not read") {
        wagame::Header header = parsed(18);
        mission_of(header).state.events[0].event.payload = std::monostate{};
        CHECK(write_error(header) == HeaderWriteError::EVENT_PAYLOAD);
        header = parsed(18);
        mission_of(header).state.sequence[4].payload = wagame::TurnNumber{};
        CHECK(write_error(header) == HeaderWriteError::EVENT_PAYLOAD);
    }

    SECTION("lengths past their length field") {
        wagame::Header header = parsed(1);
        match_of(header).local_name.bytes = Bytes(256, 'x');
        CHECK(write_error(header) == HeaderWriteError::LENGTH_OVERFLOW);
        header = parsed(18);
        mission_of(header).player_names.resize(256);
        CHECK(write_error(header) == HeaderWriteError::LENGTH_OVERFLOW);
        header = parsed(18);
        mission_of(header).state.sequence.resize(0x10000);
        CHECK(write_error(header) == HeaderWriteError::LENGTH_OVERFLOW);
        header = parsed(18);
        mission_of(header).state.events.resize(0x10000);
        CHECK(write_error(header) == HeaderWriteError::LENGTH_OVERFLOW);
    }
}

TEST_CASE("a changed header is refused, or reads back as written or as WA.exe's error", "[wagame_header]") {
    std::size_t refused_writes = 0;
    std::size_t same = 0;
    std::size_t wa_errors = 0;
    const auto check_all = [&](const wagame::Header& header) {
        for (std::size_t which = 0; which < wh::protocol::test::HEADER_MUTATION_COUNT; ++which) {
            INFO("change " << which);
            const wagame::Header changed = wh::protocol::test::mutated(header, which);
            const auto bytes = wagame::write_header(changed);
            if (!bytes) {
                ++refused_writes;
                continue;
            }

            const auto again = wagame::parse_header(*bytes, changed.container_format);
            if (!again) {
                ++wa_errors;
                continue;
            }

            CHECK(*again == changed);
            ++same;
        }
    };

    for (std::size_t number = 1; number <= vectors().size(); ++number) {
        INFO(number << ": " << vectors()[number - 1].name);

        if (vectors()[number - 1].result == 0) {
            check_all(parsed(number));
        }
    }

    for (const ReplayFile& replay : dataset_replays()) {
        INFO(replay.name);
        const auto header = wagame::parse_header(replay.header, replay.container_format);
        REQUIRE(header.has_value());
        check_all(*header);
    }

    CHECK(refused_writes > 0);
    CHECK(same > 0);
    CHECK(wa_errors > 0);
}

TEST_CASE("container formats this reader never sees are refused", "[wagame_header]") {
    const Bytes chunk = vectors().at(0).chunk;
    CHECK(wagame::parse_header(chunk, 0).error() == HeaderError::CONTAINER_FORMAT_OUT_OF_RANGE);
    CHECK(wagame::parse_header(chunk, 1).error() == HeaderError::CONTAINER_FORMAT_UNSUPPORTED);
    CHECK(wagame::parse_header(chunk, 21).error() == HeaderError::CONTAINER_FORMAT_OUT_OF_RANGE);
    CHECK(wagame::parse_header(chunk, 0xFFFF).error() == HeaderError::CONTAINER_FORMAT_OUT_OF_RANGE);
    CHECK(wagame::parse_header(chunk, 20).has_value());
}

TEST_CASE("the header of a file of WORMHEAD's own holds WORMHEAD's part", "[wagame_header]") {
    const Bytes chunk = vectors().at(0).chunk;
    const auto original = wagame::parse_header(chunk, wagame::NEWEST_FORMAT);
    REQUIRE(original.has_value());
    REQUIRE_FALSE(original.value().prefix.recorded_online);
    CHECK_FALSE(original.value().wormhead.has_value());
    const wagame::WormheadPart part{.logic_version = 0x10000, .online = true, .rules = {1, 2, 3}};
    wagame::File file;
    file.container_format = wagame::WORMHEAD_FORMAT;
    file.header = chunk;
    file.wormhead = part;

    const auto own = wagame::parse_header(file);
    REQUIRE(own.has_value());
    CHECK(own.value().wormhead == part);
    CHECK(wagame::write_header(own.value()).value() == chunk);
    wagame::Header expected = original.value();
    expected.wormhead = part;
    CHECK(own.value() == expected);

    // The chunk alone is not read as an ordinary match's.
    CHECK(wagame::parse_header(chunk, wagame::WORMHEAD_FORMAT).error() == HeaderError::CONTAINER_FORMAT_OUT_OF_RANGE);

    // A chunk that says less than its file does, or nothing.
    file.header.resize(original.value().prefix.size);
    CHECK(wagame::parse_header(file).error() == HeaderError::TRUNCATED);
    file.header = Bytes{0};
    CHECK(wagame::parse_header(file).error() == HeaderError::TRUNCATED);

    // A file of WA.exe's reads as its chunk does.
    wagame::File plain;
    plain.header = chunk;
    CHECK(wagame::parse_header(plain) == original);
}

TEST_CASE("a header no file of WORMHEAD's own can hold is refused", "[wagame_header]") {
    wagame::Header header = wagame::parse_header(vectors().at(0).chunk, wagame::NEWEST_FORMAT).value();
    header.wormhead = wagame::WormheadPart{.logic_version = 0x10000, .rules = {1}};
    REQUIRE(wagame::write_header(header).has_value());

    wagame::Header without_rules = header;
    without_rules.wormhead = wagame::WormheadPart{.logic_version = 0x10000};
    CHECK(wagame::write_header(without_rules).error() == HeaderWriteError::WORMHEAD_PART);

    wagame::Header older = header;
    older.container_format = 19;
    CHECK(wagame::write_header(older).error() == HeaderWriteError::WORMHEAD_PART);

    wagame::Header online = header;
    online.prefix.recorded_online = true;
    CHECK(wagame::write_header(online).error() == HeaderWriteError::WORMHEAD_PART);
}

TEST_CASE("the extended options' ranges, one option at a time", "[wagame_header]") {
    std::array<std::uint8_t, wagame::EXTENDED_OPTIONS_SIZE> defaults{};
    std::ranges::copy(std::span(match_of(parsed(6)).scheme.data).subspan(0x124), defaults.begin());
    CHECK(wagame::extended_options_valid(defaults));

    struct Option {
        std::uint8_t offset;
        std::uint8_t size;
        std::vector<std::uint32_t> valid;
        std::vector<std::uint32_t> invalid;
    };

    const std::vector<std::uint32_t> flag_ok{0, 1};
    const std::vector<std::uint32_t> flag_bad{2, 0x80, 0xFF};
    const std::vector<std::uint32_t> tri_ok{0, 1, 0x80};
    const std::vector<std::uint32_t> tri_bad{2, 0x7F, 0x81, 0xFF};
    std::vector<Option> options{
        {0x00, 4, {0}, {1, 0xFFFFFFFF}},
        {0x08, 4, {1, 0xC80000}, {0, 0xC80001}},
        {0x0C, 4, {0, 0x28CCC}, {0x28CCD}},
        {0x19, 1, {0, 3}, {4, 0xFF}},
        {0x1A, 1, {3}, {4}},
        {0x21, 1, {2}, {3}},
        {0x22, 1, {0, 0xFF}, {1, 0x80, 0xFE}},
        {0x24, 1, {2}, {3}},
        {0x31, 1, {1, 0xFF}, {0}},
        {0x32, 2, {1, 0xFFFF}, {0}},
        {0x34, 4, {0, 0x7FFFFFFF}, {0x80000000, 0xFFFFFFFF}},
        {0x38, 4, {0x7FFFFFFF}, {0x80000000}},
        {0x3C, 4, {0x7FFFFFFF}, {0x80000000}},
        {0x40, 4, {0x1000, 0x800000}, {0, 0xFFF, 0x800001}},
        {0x49, 1, {0xFF, 0, 1}, {2, 0xFE, 0x80, 0x7F}},
        {0x4A, 1, {2}, {3}},
        {0x4C, 4, {0, 0x10000}, {0x10001}},
        {0x50, 4, {0x4000}, {0x4001}},
        {0x55, 4, {0x10000}, {0x10001}},
        {0x5A, 1, {3}, {4}},
        {0x5B, 4, {0xC0000000, 0, 0x40000000}, {0xBFFFFFFF, 0x40000001, 0x80000000}},
        {0x68, 1, {0xFF, 2}, {3, 0xFE}},
        {0x69, 1, {5}, {6}},
        {0x6A, 1, {1, 7}, {0, 8}},
    };

    for (const std::uint8_t offset : std::to_array<std::uint8_t>(
             {0x12, 0x13, 0x17, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x23, 0x25, 0x29, 0x2A, 0x2B, 0x2C, 0x2E,
              0x46, 0x47, 0x48, 0x4B, 0x54, 0x59, 0x60, 0x61, 0x62, 0x63, 0x64, 0x66, 0x67, 0x6B, 0x6C})) {
        options.push_back({offset, 1, flag_ok, flag_bad});
    }

    for (const std::uint8_t offset : std::to_array<std::uint8_t>({0x26, 0x27, 0x28, 0x2D, 0x44, 0x45, 0x65})) {
        options.push_back({offset, 1, tri_ok, tri_bad});
    }

    // Options WA.exe does not check, or checks against their largest value.
    for (const std::uint8_t offset :
         std::to_array<std::uint8_t>({0x04, 0x05, 0x07, 0x10, 0x11, 0x14, 0x15, 0x16, 0x18, 0x2F, 0x30, 0x5F, 0x6D})) {
        options.push_back({offset, 1, {0, 0x80, 0xFF}, {}});
    }

    const auto with = [&defaults](const Option& option, std::uint32_t value) {
        auto changed = defaults;

        for (std::size_t byte = 0; byte < option.size; ++byte) {
            changed.at(option.offset + byte) = static_cast<std::uint8_t>(value >> (8 * byte));
        }

        return wagame::extended_options_valid(changed);
    };

    for (const Option& option : options) {
        INFO("option 0x" << std::hex << int{option.offset});

        for (const std::uint32_t value : option.valid) {
            CHECK(with(option, value));
        }

        for (const std::uint32_t value : option.invalid) {
            CHECK_FALSE(with(option, value));
        }
    }
}

TEST_CASE("the reserved block after a mission's state grows with the logic version", "[wagame_header]") {
    struct Reserved {
        std::int32_t logic;
        std::size_t size;
    };

    const std::array<Reserved, 16> sizes{{{-4, 0},
                                          {13, 0},
                                          {14, 4},
                                          {15, 4},
                                          {16, 5},
                                          {22, 5},
                                          {23, 8},
                                          {24, 10},
                                          {28, 10},
                                          {29, 15},
                                          {30, 15},
                                          {31, 20},
                                          {40, 20},
                                          {41, 20},
                                          {76, 20},
                                          {500, 20}}};
    for (const auto& [logic, size] : sizes) {
        INFO("logic version " << logic);
        CHECK(wagame::mission_reserved_size(logic) == size);
    }
}

TEST_CASE("WA.exe's return values for the header chunk's failures", "[wagame_header]") {
    for (const HeaderError error :
         {HeaderError::UNKNOWN_SCHEME_VERSION, HeaderError::EXTENDED_SCHEME_BEFORE_FORMAT_20,
          HeaderError::EXTENDED_SCHEME_TOO_LONG, HeaderError::CONTAINER_FORMAT_OUT_OF_RANGE}) {
        CHECK(wagame::original_result(error) == -3);
    }

    for (const HeaderError error :
         {HeaderError::BAD_SCHEME_MAGIC, HeaderError::SCHEME_LENGTH_MISMATCH, HeaderError::EXTENDED_SCHEME_TOO_SHORT,
          HeaderError::EXTENDED_OPTIONS_INVALID, HeaderError::STRING_TOO_LONG, HeaderError::TOO_FEW_PLAYERS_FOR_PEERS,
          HeaderError::FIRST_PLAYER_SLOT_EMPTY, HeaderError::LOCAL_SLOT_NOT_PRESENT,
          HeaderError::TEAM_PLAYER_OUT_OF_RANGE, HeaderError::TEAM_ALLIANCE_OUT_OF_RANGE,
          HeaderError::WORM_COUNT_OUT_OF_RANGE, HeaderError::NO_TEAMS, HeaderError::LEAD_ALLIANCE_OUT_OF_RANGE,
          HeaderError::FIRST_TEAM_OUT_OF_RANGE, HeaderError::WORM_SELECT_OUT_OF_RANGE,
          HeaderError::MISSION_NAME_COUNT_OUT_OF_RANGE, HeaderError::MISSION_FIXED_WEAPON_OUT_OF_RANGE,
          HeaderError::MISSION_EVENT_COUNT_OUT_OF_RANGE}) {
        CHECK(wagame::original_result(error) == -2);
    }

    CHECK(wagame::original_result(HeaderError::CONTAINER_FORMAT_UNSUPPORTED) == -9);
}

TEST_CASE("a prefix WA.exe refuses fails parse_header the same way", "[wagame_header]") {
    const auto header = wagame::parse_header(hex("00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 04"), 20);
    REQUIRE_FALSE(header.has_value());
    CHECK(header.error() == HeaderError::BODY_KIND_OUT_OF_RANGE);
}
