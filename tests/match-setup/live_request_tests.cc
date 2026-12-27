// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::live_request: the lobby's teams as the lobby copies them
// from the team store, and, on the installed game (WA_GAME_DIR, not on CI),
// every offline match WA.exe recorded in User\Games set up again from the team
// file and the choices its header shows: the request is the header's but for
// what only a played recording has, the header written from it is the file's,
// and the match starts with the checksum WA.exe sent as command 9. A match on
// a map of the map library (descriptor kind -2) is chosen by its name, as the
// screen chooses it, and the rest by their theme file.
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/assets/maps/map.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>

#include <support/builtin_schemes_program.hh>
#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/installed_schemes.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace wagame = wh::protocol::wagame;
namespace assets = wh::assets;
using wh::match_setup::LiveChoices;
using wh::sim::setup::SetupBlocker;
using wh::sim::setup::TeamChoice;

namespace {

std::vector<std::uint8_t> bytes_of(std::string_view text) {
    std::vector<std::uint8_t> bytes(text.size());
    std::ranges::transform(text, bytes.begin(), [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

// A team as the editor leaves it: names, a speech bank and fanfare, grave
// 3 and a flag with a few colours.
assets::Team edited_team() {
    assets::Team team;
    team.name = assets::make_team_name("Red Sock");

    for (std::size_t worm = 0; worm < team.worm_names.size(); ++worm) {
        team.worm_names[worm] = assets::make_team_name(std::format("Worm {}", worm));
    }

    team.speech_bank = assets::make_team_path("Thrombosis1");
    team.speech_bank_built_in = 1;
    team.fanfare = assets::make_team_path("Fanfare3");
    team.fanfare_built_in = 0;
    team.grave = 3;
    team.team_weapon = assets::TeamWeapon::MAD_COW;
    team.flag.palette[1] = {.colour = {.red = 10, .green = 20, .blue = 30}, .unused = 0};
    team.flag.palette[255] = {.colour = {.red = 1, .green = 2, .blue = 3}, .unused = 4};
    team.flag.pixels[0] = 1;
    team.flag.pixels[339] = 255;
    return team;
}

// data\current.thm of a generated map.
std::vector<std::uint8_t> generated_thm() {
    std::vector<std::uint8_t> thm{2, 0, 0, 0};
    assets::MapHeader header;
    header.seed = 1234;
    header.object_seed = 5678;
    header.terrain_word = 3;
    const auto bytes = assets::write_map_header(header);
    thm.insert(thm.end(), bytes.begin(), bytes.end());
    return thm;
}

// The map a recording's descriptor shows, chosen as the screen chooses it:
// a map of the map library (kind -2) by its name, the descriptor's seed the
// rolling seed; any other map by its theme file, with the match's seed.
void choose_recorded_map(LiveChoices& choices, std::span<const std::uint8_t> descriptor, std::uint32_t match_seed) {
    const auto map = wh::match_setup::map_request(descriptor);
    if (map && map.value().descriptor_kind == wh::sim::MapKind::NAMED) {
        const std::vector<std::uint8_t>& name = map.value().name;
        choices.map_thm.clear();
        std::string text;
        std::ranges::transform(name.begin(), std::ranges::find(name, std::uint8_t{0}), std::back_inserter(text),
                               [](std::uint8_t byte) { return static_cast<char>(byte); });
        choices.named_map = std::move(text);
        choices.rolling_seed = map.value().seed;
        return;
    }

    choices.map_thm.assign(descriptor.begin(), descriptor.end());
    choices.named_map.reset();
    choices.rolling_seed = match_seed;
}

LiveChoices two_teams() {
    LiveChoices choices;
    const assets::SchemeBody intermediate = wh::assets::test::made_builtin_schemes().load(2);
    std::ranges::copy(intermediate.bytes, choices.scheme.begin());
    choices.builtin_scheme = 2;
    choices.teams.push_back({.team = edited_team(), .store_index = 4, .alliance = 0, .worm_count = 3, .handicap = 0});
    choices.teams.push_back({.team = edited_team(), .store_index = 7, .alliance = 1, .worm_count = 8, .handicap = 2});
    choices.map_thm = generated_thm();
    choices.rolling_seed = 0xDEADBEEF;
    return choices;
}

}  // namespace

TEST_CASE("a lobby team is the store's record with the lobby's alliance, worms and handicap", "[live request]") {
    const TeamChoice team = wh::match_setup::live_team(
        {.team = edited_team(), .store_index = 9, .alliance = 4, .worm_count = 6, .handicap = -1});
    CHECK(team.player == 0);
    CHECK(team.alliance == 4);
    CHECK(team.wins == 0);
    CHECK(team.name == TeamChoice::Name{bytes_of("Red Sock")});
    CHECK(team.worm_names[0] == TeamChoice::Name{bytes_of("Worm 0")});
    CHECK(team.worm_names[7] == TeamChoice::Name{bytes_of("Worm 7")});
    CHECK(team.speech_from_data_root);
    CHECK(team.speech_bank == bytes_of("Thrombosis1"));
    CHECK(team.fanfare == bytes_of("Fanfare3"));
    CHECK(team.fanfare_built_in == std::optional<std::uint8_t>{std::uint8_t{0}});
    CHECK(team.worm_count == 6);
    CHECK(team.handicap == -1);
    CHECK(team.passive == 0);
    CHECK(team.store_index == 9);
    CHECK(team.team_weapon == static_cast<std::int8_t>(assets::TeamWeapon::MAD_COW));
    CHECK(team.gravestone == 3);
    // The palettes as the store keeps them: red, green, blue and a fourth byte.
    CHECK(team.flag_palette[4] == 10);
    CHECK(team.flag_palette[5] == 20);
    CHECK(team.flag_palette[6] == 30);
    CHECK(team.flag_palette[0x3FF] == 4);
    CHECK(team.flag_pixels[0] == 1);
    CHECK(team.flag_pixels[339] == 255);
    // A standard grave carries no picture.
    CHECK(std::ranges::all_of(team.grave_palette, [](std::uint8_t byte) { return byte == 0; }));
    CHECK(std::ranges::all_of(team.grave_pixels, [](std::uint8_t byte) { return byte == 0; }));
}

TEST_CASE("a lobby team with its own grave carries the grave's picture", "[live request]") {
    assets::Team team = edited_team();
    team.grave = -1;
    assets::CustomGrave grave;
    grave.picture.palette[2] = {.colour = {.red = 7, .green = 8, .blue = 9}, .unused = 0};
    grave.picture.pixels[767] = 2;
    team.custom_grave = grave;
    const TeamChoice choice =
        wh::match_setup::live_team({.team = team, .store_index = 0, .alliance = 0, .worm_count = 3, .handicap = 0});
    CHECK(choice.gravestone == -1);
    CHECK(choice.grave_palette[8] == 7);
    CHECK(choice.grave_palette[10] == 9);
    CHECK(choice.grave_pixels[767] == 2);

    // Changed to one of the game's graves, the record keeps the picture.
    team.grave = 4;
    const TeamChoice kept =
        wh::match_setup::live_team({.team = team, .store_index = 0, .alliance = 0, .worm_count = 3, .handicap = 0});
    CHECK(kept.gravestone == 4);
    CHECK(kept.grave_palette[8] == 7);
    CHECK(kept.grave_pixels[767] == 2);
}

TEST_CASE("an offline match's request is logic version 500, unrecorded, with no player slots", "[live request]") {
    const LiveChoices choices = two_teams();
    const auto live = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(live.has_value());
    const wh::sim::setup::MatchRequest& request = live.value().request;
    CHECK(request.logic_version == 500);
    CHECK_FALSE(request.plays_recording);
    CHECK(request.container_format == 0);
    CHECK(request.header_format == 0);
    CHECK(request.build == 0);
    CHECK(request.history.empty());
    CHECK_FALSE(request.recorded_online);
    CHECK(request.peers == 0);
    CHECK(request.scheme == choices.scheme);
    CHECK(request.builtin_scheme == 2);
    const auto resource = wh::assets::test::made_builtin_schemes().file(2);
    CHECK(std::ranges::equal(request.builtin_resource, resource));
    CHECK(request.blood_default == 1);
    CHECK(request.rope_knock_default == 0);
    CHECK(request.local_slot == 0);
    CHECK(request.local_name.empty());
    CHECK(std::ranges::none_of(request.players, [](const auto& player) { return player.has_value(); }));
    REQUIRE(request.teams[0].has_value());
    REQUIRE(request.teams[1].has_value());
    CHECK(request.teams[1].value() == wh::match_setup::live_team(choices.teams[1]));
    CHECK_FALSE(request.teams[2].has_value());
    CHECK(request.alliances == wh::sim::setup::AllianceChoice{});
    CHECK(request.rolling_seed == 0xDEADBEEF);
    CHECK(request.map == wh::sim::setup::MatchRequest::MapRequest{});
    const auto* thm = std::get_if<assets::ThmFile>(&live.value().land);
    REQUIRE(thm != nullptr);
    CHECK(thm->type == assets::ThmType::GENERATED);
    CHECK(thm->header.seed == 1234);
}

TEST_CASE("an offline match on an image landscape is the library's map by name, its seed the rolling seed",
          "[live request]") {
    LiveChoices choices = two_teams();
    choices.map_thm.clear();
    choices.named_map = "Paris";
    const auto live = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(live.has_value());
    const wh::sim::setup::MatchRequest& request = live.value().request;
    CHECK(request.map ==
          wh::sim::setup::MatchRequest::MapRequest{
              .descriptor_kind = wh::sim::MapKind::NAMED, .seed = 0xDEADBEEF, .number = 0, .name = bytes_of("Paris")});
    CHECK(request.rolling_seed == 0xDEADBEEF);
    const auto* named = std::get_if<assets::NamedMap>(&live.value().land);
    REQUIRE(named != nullptr);
    CHECK(named->name == "Paris");
    // The screen keeps 32 bytes of a longer name.
    choices.named_map = std::string(40, 'x');
    const auto truncated = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(truncated.has_value());
    CHECK(truncated.value().request.map.name == bytes_of(std::string(32, 'x')));
}

TEST_CASE("a recording on a map of the map library sets the match up on that map by name", "[live request]") {
    // The descriptor WA.exe wrote for "Horny" and rolling seed 0x38B5FAFB:
    // kind -2, the seed, the name without its terminator.
    std::vector<std::uint8_t> descriptor{0xFE, 0xFF, 0xFF, 0xFF, 0xFB, 0xFA, 0xB5, 0x38};
    const std::vector<std::uint8_t> name = bytes_of("Horny");
    descriptor.insert(descriptor.end(), name.begin(), name.end());
    LiveChoices choices = two_teams();
    choose_recorded_map(choices, descriptor, 0x1234);
    CHECK(choices.map_thm.empty());
    CHECK(choices.named_map == std::optional<std::string>{"Horny"});
    CHECK(choices.rolling_seed == 0x38B5FAFB);
    const auto live = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(live.has_value());
    CHECK(live.value().request.map == wh::match_setup::map_request(descriptor).value());
    CHECK(wh::match_setup::recorded_map_block(live.value().request.map) == descriptor);
    const auto* named = std::get_if<assets::NamedMap>(&live.value().land);
    REQUIRE(named != nullptr);
    CHECK(named->name == "Horny");

    // A generated map is its theme file, with the match's seed.
    choose_recorded_map(choices, generated_thm(), 0x1234);
    CHECK(choices.map_thm == generated_thm());
    CHECK_FALSE(choices.named_map.has_value());
    CHECK(choices.rolling_seed == 0x1234);
    const auto generated = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(generated.has_value());
    CHECK(generated.value().request.map == wh::sim::setup::MatchRequest::MapRequest{});
}

TEST_CASE("the recorded map block of a map without a theme file is its kind, seed and name or number",
          "[live request]") {
    const std::vector<std::uint8_t> seeded{0xFF, 0xFF, 0xFF, 0xFF, 0x78, 0x56, 0x34, 0x12};
    CHECK(wh::match_setup::recorded_map_block(
              {.descriptor_kind = wh::sim::MapKind::SEEDED, .seed = 0x12345678, .number = 7, .name = {}}) == seeded);
    // The name up to its terminator, without it.
    std::vector<std::uint8_t> name = bytes_of("Paris");
    name.push_back(0);
    name.push_back('z');
    const std::vector<std::uint8_t> named{0xFE, 0xFF, 0xFF, 0xFF, 1, 0, 0, 0, 'P', 'a', 'r', 'i', 's'};
    CHECK(wh::match_setup::recorded_map_block(
              {.descriptor_kind = wh::sim::MapKind::NAMED, .seed = 1, .number = 0, .name = name}) == named);
    const std::vector<std::uint8_t> numbered{0xFC, 0xFF, 0xFF, 0xFF, 2, 0, 0, 0, 9, 0, 0, 0};
    CHECK(wh::match_setup::recorded_map_block(
              {.descriptor_kind = wh::sim::MapKind::NUMBER_4, .seed = 2, .number = 9, .name = {}}) == numbered);
    // Every replay of the dataset whose map has no theme file (an image
    // landscape, T17Space): its block written again from the request it
    // gives.
    std::size_t blocks = 0;

    for (const auto& entry : std::filesystem::directory_iterator(wh::testing::replays())) {
        if (entry.path().extension() != ".WAgame") {
            continue;
        }

        const auto bytes = wh::sim::testing::file_bytes(entry.path());
        if (wh::sim::testing::pointer_file(bytes)) {
            continue;
        }

        INFO(entry.path().filename().string());
        const auto file = wagame::parse(bytes);
        if (!file) {
            continue;
        }

        const auto map = wh::match_setup::map_request(file->map_descriptor);
        if (!map || wh::sim::theme_file(map.value().descriptor_kind)) {
            continue;
        }

        CHECK(wh::match_setup::recorded_map_block(map.value()) == file->map_descriptor);
        ++blocks;
    }

    CHECK(blocks > 0);
}

TEST_CASE("an offline match takes a scheme file without a built-in resource", "[live request]") {
    LiveChoices choices = two_teams();
    choices.builtin_scheme = -1;
    const auto live = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(live.has_value());
    CHECK(live.value().request.builtin_resource.empty());
}

TEST_CASE("an offline match stops on no teams, seven, a computer team or a refused map", "[live request]") {
    LiveChoices none = two_teams();
    none.teams.clear();
    CHECK(wh::match_setup::live_request(none, wh::assets::test::made_builtin_schemes()).error().blocker ==
          SetupBlocker::UNPORTED);
    LiveChoices seven = two_teams();
    seven.teams.resize(7, seven.teams.front());
    CHECK(wh::match_setup::live_request(seven, wh::assets::test::made_builtin_schemes()).error().blocker ==
          SetupBlocker::UNPORTED);
    LiveChoices computer = two_teams();
    computer.teams[1].team.cpu_level = 3;
    CHECK(wh::match_setup::live_request(computer, wh::assets::test::made_builtin_schemes()).error().blocker ==
          SetupBlocker::COMPUTER_TEAM);
    LiveChoices unknown_map = two_teams();
    unknown_map.map_thm = {9, 0, 0, 0};
    CHECK(wh::match_setup::live_request(unknown_map, wh::assets::test::made_builtin_schemes()).error().blocker ==
          SetupBlocker::REFUSED_BY_WA);
}

TEST_CASE("an offline match checks its WORMHEAD rules block", "[live request]") {
    LiveChoices choices = two_teams();
    const auto plain = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(plain.has_value());
    CHECK_FALSE(plain->request.wormhead_rules.has_value());

    // The default block with no active rule is the WA path, request and all.
    const auto default_block = assets::write_wormhead_rules(assets::WormheadRules{});
    REQUIRE(default_block.has_value());
    choices.wormhead_rules = default_block.value();
    const auto defaulted = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(defaulted.has_value());
    CHECK_FALSE(defaulted->request.wormhead_rules.has_value());
    CHECK(defaulted->request == plain->request);

    // Unreadable bytes are unreadable, not unplayable.
    choices.wormhead_rules = {assets::WORMHEAD_RULES_VERSION, 1};
    const auto unreadable = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE_FALSE(unreadable.has_value());
    CHECK(unreadable.error().blocker == SetupBlocker::UNREADABLE_RULES);

    // Active rules this build cannot play are refused, as are a race without
    // a finish zone.
    choices.wormhead_rules = assets::write_wormhead_rules({.fog_of_war = assets::WormheadFogOfWarRule{}}).value();
    const auto unsupported = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE_FALSE(unsupported.has_value());
    CHECK(unsupported.error().blocker == SetupBlocker::UNPLAYABLE_RULES);
    // Standard sequential and simultaneous turns with SETTLE or IMMEDIATE are
    // playable here.
    choices.wormhead_rules = assets::write_wormhead_rules({.turn_mode = assets::WormheadTurnMode::SEQUENTIAL,
                                                           .turn_end = assets::WormheadTurnEndPolicy::IMMEDIATE})
                                 .value();
    const auto sequential_immediate = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(sequential_immediate.has_value());
    REQUIRE(sequential_immediate->request.wormhead_rules.has_value());
    CHECK(sequential_immediate->request.wormhead_rules.value().turn_mode == wh::sim::WormheadTurnMode::SEQUENTIAL);
    CHECK(sequential_immediate->request.wormhead_rules.value().turn_end == wh::sim::WormheadTurnEndPolicy::IMMEDIATE);
    choices.wormhead_rules = assets::write_wormhead_rules({.turn_mode = assets::WormheadTurnMode::SIMULTANEOUS,
                                                           .turn_end = assets::WormheadTurnEndPolicy::SETTLE})
                                 .value();
    const auto supported = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(supported.has_value());
    REQUIRE(supported->request.wormhead_rules.has_value());
    CHECK(supported->request.wormhead_rules.value().turn_mode == wh::sim::WormheadTurnMode::SIMULTANEOUS);
    choices.wormhead_rules = assets::write_wormhead_rules({.turn_mode = assets::WormheadTurnMode::SIMULTANEOUS,
                                                           .turn_end = assets::WormheadTurnEndPolicy::IMMEDIATE})
                                 .value();
    const auto simultaneous_immediate =
        wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(simultaneous_immediate.has_value());
    REQUIRE(simultaneous_immediate->request.wormhead_rules.has_value());
    CHECK(simultaneous_immediate->request.wormhead_rules.value().turn_mode == wh::sim::WormheadTurnMode::SIMULTANEOUS);
    CHECK(simultaneous_immediate->request.wormhead_rules.value().turn_end == wh::sim::WormheadTurnEndPolicy::IMMEDIATE);
    choices.wormhead_rules = assets::write_wormhead_rules({.game_mode = assets::WormheadGameMode::RACE}).value();
    const auto unplayable = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE_FALSE(unplayable.has_value());
    CHECK(unplayable.error().blocker == SetupBlocker::UNPLAYABLE_RULES);
}

TEST_CASE("WA.exe's offline matches set up from the team file give their recorded start", "[live request]") {
    const wh::filesystem::GameFolder folder(WA_GAME_DIR);
    const auto team_file = folder.read("User\\Teams\\WG.WGT");
    if (!folder.read("DATA\\Gfx\\Gfx.dir") || !team_file.has_value()) {
        SKIP("no installed game in " WA_GAME_DIR);
        return;
    }

    const auto store = assets::read_team_file(team_file.value());
    REQUIRE(store.has_value());
    const std::vector<assets::Team>& teams = store.value().file.teams;
    std::size_t matches = 0;

    for (const auto& entry : std::filesystem::directory_iterator(folder.root() / "User" / "Games")) {
        const std::string name = entry.path().filename().string();
        if (!name.contains("[Offline]")) {
            continue;
        }

        const auto bytes = wh::sim::testing::file_bytes(entry.path());
        const auto file = wagame::parse(bytes);
        REQUIRE(file.has_value());
        const auto header = wagame::parse_header(file.value().header, file.value().container_format);
        REQUIRE(header.has_value());

        // Matches of logic version 500, from this install's team file.
        if (header.value().prefix.logic_version != wh::match_setup::LIVE_LOGIC_VERSION) {
            continue;
        }

        INFO(name);
        const auto& match = std::get<wagame::MatchSetup>(header.value().setup);
        auto expected =
            wh::match_setup::request_from_header(header.value(), {}, wh::testing::installed_builtin_schemes());
        REQUIRE(expected.has_value());

        LiveChoices choices;
        choices.scheme = expected.value().scheme;
        choices.builtin_scheme = expected.value().builtin_scheme;

        for (const auto& slot : header.value().teams) {
            if (!slot) {
                continue;
            }

            const auto index = static_cast<std::size_t>(slot->store_index);
            REQUIRE(index < teams.size());
            choices.teams.push_back({.team = teams[index],
                                     .store_index = slot->store_index,
                                     .alliance = slot->alliance,
                                     .worm_count = slot->worm_count,
                                     .handicap = slot->handicap});
        }

        choose_recorded_map(choices, file.value().map_descriptor, match.seed);
        choices.blood_default = match.blood_level_default;
        choices.rope_knock_default = match.rope_pushes_worm_default;
        const auto live = wh::match_setup::live_request(choices, wh::testing::installed_builtin_schemes());
        REQUIRE(live.has_value());

        // The header's request but for what a played recording has.
        wh::sim::setup::MatchRequest& recorded = expected.value();
        recorded.plays_recording = false;
        recorded.container_format = 0;
        recorded.header_format = 0;
        recorded.build = 0;
        recorded.history.clear();
        recorded.map = live.value().request.map.descriptor_kind == wh::sim::MapKind::NAMED
                           ? wh::match_setup::map_request(file.value().map_descriptor).value()
                           : wh::sim::setup::MatchRequest::MapRequest{};
        CHECK(live.value().request == recorded);
        // And WA.exe writes the header back from it.
        const auto created = wagame::write_header(
            wh::match_setup::header_from_request(live.value().request, header.value().prefix.times.back().time));
        REQUIRE(created.has_value());
        CHECK(created.value() == file.value().header);

        const auto set_up = wh::match_setup::set_up_match(live.value().request, live.value().land, folder,
                                                          wh::match_setup::GfxArchive::GFX);
        REQUIRE(set_up.has_value());
        const auto body = wagame::decode_body(
            file.value().body, wagame::replay_stream(file.value().container_format, header.value().prefix));
        REQUIRE(body.has_value());
        const auto start = std::ranges::find_if(body.value(), [](const wagame::RecordedCommand& command) {
            return command.command.id == wh::protocol::commands::Id::START_CHECKSUM;
        });

        // A match quit before its first frame sent none.
        if (start == body.value().end()) {
            continue;
        }

        CHECK(set_up.value().start_checksum == static_cast<std::uint32_t>(start->command.payload.word(0)));
        ++matches;
    }

    CHECK(matches > 0);
}
