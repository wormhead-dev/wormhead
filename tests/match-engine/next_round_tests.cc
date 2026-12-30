// SPDX-License-Identifier: GPL-3.0-or-later
// The next round against WA.exe's: the replay dataset's consecutive rounds
// of one match (WH_REPLAYS_DIR, found by their seeds: a round's
// rolling seed is the one the round before rolled on to). Each first round
// is set up from its header and played through wh-sim to its end; its
// results, counted (wh::sim::setup::count_round) and carried into the next
// round's request (next_round_request), must give the request of the next
// round's header: the teams with their wins, the scheme, the alliances'
// order and stocked weapons, and the rolling seed.
#include <wh/filesystem/game_folder.hh>
#include <wh/match_engine/playback.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/setup/next_round.hh>
#include <wh/sim/state/manager.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/installed_schemes.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#ifndef WA_GAME_DIR
#error "WA_GAME_DIR must name the installed game (the repository's WA folder)"
#endif
namespace sim = wh::sim;
namespace wagame = wh::protocol::wagame;
using sim::setup::RoundOutcome;

namespace {

struct Pair {
    std::string_view played;
    std::string_view next;
};

// Every pair of the dataset whose second round's seed is the first's rolled
// on, and whose earlier games are the first's plus one; from logic version
// 165 to 500, online and with stockpiling (213496, 213497 anti, 94970).
constexpr std::array PAIRS{
    Pair{"files-file-2397~1", "files-file-2397~2"},       Pair{"files-file-2397~2", "files-file-2397~3"},
    Pair{"files-file-2397~3", "files-file-2397~4"},       Pair{"league-game-116299-1", "league-game-116301-1"},
    Pair{"league-game-137658-1", "league-game-137659-1"}, Pair{"league-game-169991-1", "league-game-169991-2"},
    Pair{"league-game-170001-1", "league-game-170001-2"}, Pair{"league-game-170001-2", "league-game-170001-3"},
    Pair{"league-game-170001-3", "league-game-170001-4"}, Pair{"league-game-202473-1", "league-game-202474-1"},
    Pair{"league-game-213496-1", "league-game-213496-2"}, Pair{"league-game-213496-2", "league-game-213496-3"},
    Pair{"league-game-213497-1", "league-game-213497-2"}, Pair{"league-game-213497-2", "league-game-213497-3"},
    Pair{"league-game-213497-3", "league-game-213497-4"}, Pair{"league-game-213499-1", "league-game-213499-2"},
    Pair{"league-game-73948-1", "league-game-73952-1"},   Pair{"league-game-73952-1", "league-game-73949-1"},
    Pair{"league-game-73949-1", "league-game-73950-1"},   Pair{"league-game-73950-1", "league-game-73953-1"},
    Pair{"league-game-73953-1", "league-game-73954-1"},   Pair{"league-game-73954-1", "league-game-73951-1"},
    Pair{"league-game-94970-1", "league-game-94970-2"},
};

struct Replay {
    wagame::File file;
    wagame::Header header;
    sim::setup::MatchRequest request;
};

Replay replay(std::string_view name) {
    const auto path = wh::testing::replays() / std::format("{}.WAgame", name);
    const auto bytes = sim::testing::file_bytes(path);
    auto file = wagame::parse(bytes);
    REQUIRE(file.has_value());
    auto header = wagame::parse_header(file->header, file->container_format);
    REQUIRE(header.has_value());
    auto request = wh::match_setup::request_from_header(header.value(), {}, wh::testing::installed_builtin_schemes());
    REQUIRE(request.has_value());
    const auto map = wh::match_setup::map_request(file->map_descriptor);
    REQUIRE(map.has_value());
    request->map = map.value();
    return {
        .file = std::move(file).value(), .header = std::move(header).value(), .request = std::move(request).value()};
}

// The engine's end state once the recording is played: 3 once the manager saw
// the round over, else what a peer's end of the match (command 22) left, when
// its first word is 0, 1 or 2.
sim::EndState end_state(const sim::MatchState& state, std::span<const wagame::RecordedCommand> recorded) {
    const auto* root = state.objects.find(state.objects.root());
    REQUIRE(root != nullptr);

    if (std::get<sim::Manager>(root->kind).turn.round_over != 0) {
        return sim::EndState::ROUND_OVER;
    }

    for (const wagame::RecordedCommand& command : recorded) {
        const sim::Command step = wh::match_engine::step_command(command.command);
        if (step.id == sim::MessageId::MATCH_END && !step.payload.empty() && step.payload[0] >= 0 &&
            step.payload[0] <= 2) {
            return static_cast<sim::EndState>(step.payload[0]);
        }
    }

    return sim::EndState::PLAYING;
}

}  // namespace

TEST_CASE("a played round's results give the next round's request WA.exe wrote", "[next round][dataset]") {
    const wh::filesystem::GameFolder folder(WA_GAME_DIR);
    if (!folder.read("DATA\\Gfx\\Gfx.dir")) {
        SKIP("no installed game in " WA_GAME_DIR);
        return;
    }

    for (const Pair& pair : PAIRS) {
        INFO(std::format("{} -> {}", pair.played, pair.next));
        const Replay played = replay(pair.played);
        const Replay next = replay(pair.next);
        const auto source = wh::match_setup::land_source(played.file.map_descriptor);
        REQUIRE(source.has_value());
        wh::match_setup::SetupTrace trace;
        auto set_up = wh::match_setup::set_up_match(played.request, source.value(), folder,
                                                    wh::match_setup::GfxArchive::GFX, &trace);
        REQUIRE(set_up.has_value());
        const auto commands = wagame::decode_body(
            played.file.body, wagame::replay_stream(played.file.container_format, played.header.prefix));
        REQUIRE(commands.has_value());
        sim::MatchState& state = set_up->built->state;
        const wh::match_engine::PlaybackResult result = wh::match_engine::play_back(
            state, commands.value(), set_up->start_checksum,
            {.engine_frames = wagame::engine_runs_frames(played.file.container_format, played.header.prefix)});
        REQUIRE(result.finished);
        REQUIRE(result.missing_checks == 0);

        const sim::RoundResults results = sim::round_results(state, end_state(state, commands.value()));
        const auto counted = sim::setup::count_round(played.request, *trace.launched, results);
        REQUIRE(counted.has_value());
        INFO(std::format("end state {}, top team {}", std::to_underlying(results.end_state), results.top_team));
        CHECK(counted->outcome == RoundOutcome::NEXT_ROUND);
        const sim::setup::MatchRequest ours =
            sim::setup::next_round_request(counted->request, *trace.launched, results);
        CHECK(ours.teams == next.request.teams);
        CHECK(ours.scheme == next.request.scheme);
        CHECK(ours.alliances == next.request.alliances);
        CHECK(ours.rolling_seed == next.request.rolling_seed);
    }
}
