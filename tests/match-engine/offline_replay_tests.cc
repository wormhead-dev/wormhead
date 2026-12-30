// SPDX-License-Identifier: GPL-3.0-or-later
// The recording of a live match against WA.exe's own: every offline match
// WA.exe recorded in WA\User\Games (WA/ at the repository root, not on CI) set
// up again from the team file and its header's choices
// (wh::match_setup::live_request) and played live through Engine with the
// teams' commands its body holds, a clock that tells the times its timing
// reports show, and the recording on. The header WA.exe writes for the request
// is compared with the file's, what Engine records with the body, command for
// command, and the whole file once the body is alike.
//
// wh-sim's playback of these files does not reach their first sync point
// with the checksum they hold, and where wh-sim's state parts from theirs, so
// do the commands. The test pins how much of each is alike; the parity
// matches' recordings, played back, are what the checksums are checked
// against (parity_tests.cc).
#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_engine/engine.hh>
#include <wh/match_engine/playback.hh>
#include <wh/match_engine/recording.hh>
#include <wh/match_engine/step_feed.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/messages/sync_command.hh>

#include <support/dataset_files.hh>
#include <support/installed_schemes.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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
#include <vector>

#ifndef WA_GAME_DIR
#error "WA_GAME_DIR must name the installed game (the repository's WA folder)"
#endif

using namespace wh::match_engine;
namespace sim = wh::sim;
namespace wagame = wh::protocol::wagame;
namespace assets = wh::assets;

namespace {

// What the engine makes of a step itself; the rest is the teams' input.
bool engine_command(const sim::Command& command) {
    switch (static_cast<int>(command.id)) {
    case 2:    // the frame
    case 8:    // the last sync point's checksum
    case 9:    // the start checksum
    case 12:   // the timing report
    case 22:   // the recording's end
    case 23:   // the announcement, and the manager's command of message PRODUCE_INPUT
    case 108:  // the engine's own frame
        return true;
    default:
        return false;
    }
}

bool frame_end(const sim::Command& command) {
    return command.id == sim::MessageId::FRAME || command.id == sim::MessageId::END_OF_INPUT;
}

std::string describe(std::span<const sim::Command> commands) {
    std::string text;

    for (const sim::Command& command : commands) {
        text += std::format("{}(", static_cast<int>(command.id));

        for (const std::int32_t word : command.payload) {
            text += std::format(" {}", word);
        }

        text += " ) ";
    }

    return text;
}

// The recorded steps: each step's commands up to and including its frame.
std::vector<std::vector<sim::Command>> steps_of(std::span<const sim::Command> recorded) {
    std::vector<std::vector<sim::Command>> steps(1);

    for (const sim::Command& command : recorded) {
        steps.back().push_back(command);

        if (frame_end(command)) {
            steps.emplace_back();
        }
    }

    return steps;
}

// The teams' commands of each recorded step, in their order.
class RecordedInput final : public LiveInput {
public:
    explicit RecordedInput(const std::vector<std::vector<sim::Command>>& steps) : steps_(steps) {}

    std::vector<sim::Command> produce(const sim::MatchState& /*match*/) override {
        std::vector<sim::Command> input;

        if (next_ < steps_.size()) {
            std::ranges::copy_if(steps_[next_], std::back_inserter(input),
                                 [](const sim::Command& command) { return !engine_command(command); });
        }

        ++next_;
        return input;
    }

    sim::LocalInput keys(const sim::MatchState& /*match*/) override { return {}; }

private:
    const std::vector<std::vector<sim::Command>>& steps_;
    std::size_t next_ = 0;
};

// The clock, moved before each step by what makes its timing report the
// recorded one: the report is late + (missed << 8) + 0x02020202, late below
// 0xFE, or 0xFE + (whole seconds << 16) once a report is 0xFE late or more;
// missed counts the engine frames past the first of each displayed frame.
class RecordedClock {
public:
    // The engine frames past the first the displayed frames ran since the
    // last report.
    std::int32_t expect(std::span<const sim::Command> commands, std::int32_t carry) {
        elapsed_.reset();

        for (const sim::Command& command : commands) {
            if (command.id != sim::TimingReport::ID || command.payload.size() != 2) {
                continue;
            }

            const std::uint32_t report = static_cast<std::uint32_t>(command.payload[0]) - 0x02020202u;
            const std::int64_t due = 32 - carry;
            if ((report & 0xFF) < 0xFE) {
                elapsed_ = due + (report & 0xFF);
                return static_cast<std::int32_t>((report >> 8) & 0xFF);
            }

            const std::uint32_t rest = report - 0xFE;
            elapsed_ = std::max<std::int64_t>(static_cast<std::int64_t>(rest >> 16) * 64, due + 0xFE);
            return static_cast<std::int32_t>((rest >> 8) & 0xFF);
        }

        return 0;
    }

    std::uint64_t read() {
        if (elapsed_) {
            now_ += static_cast<std::uint64_t>(elapsed_.value());
            elapsed_.reset();
        }

        return now_;
    }

private:
    std::optional<std::int64_t> elapsed_;
    std::uint64_t now_ = 1000;
};

// The file as wh-sim-replay plays a .WAgame: set up from its header and map
// alone, its body through wh::match_engine::play_back.
wh::match_engine::PlaybackResult play_file(const wh::filesystem::GameFolder& folder,
                                           std::span<const std::uint8_t> bytes) {
    const auto file = wagame::parse(bytes);
    REQUIRE(file.has_value());
    const auto header = wagame::parse_header(file->header, file->container_format);
    REQUIRE(header.has_value());
    auto request = wh::match_setup::request_from_header(header.value(), {}, wh::testing::installed_builtin_schemes());
    REQUIRE(request.has_value());
    const auto map = wh::match_setup::map_request(file->map_descriptor);
    REQUIRE(map.has_value());
    request->map = map.value();
    const auto source = wh::match_setup::land_source(file->map_descriptor);
    REQUIRE(source.has_value());
    auto set_up =
        wh::match_setup::set_up_match(request.value(), source.value(), folder, wh::match_setup::GfxArchive::GFX);
    REQUIRE(set_up.has_value());
    const auto commands =
        wagame::decode_body(file->body, wagame::replay_stream(file->container_format, header->prefix));
    REQUIRE(commands.has_value());
    return wh::match_engine::play_back(set_up->built->state, commands.value(), set_up->start_checksum);
}

struct Outcome {
    std::size_t steps = 0;
    std::size_t commands = 0;  // alike from the start, the sync checksums aside
    bool whole = false;        // every command alike, the sync checksums aside
    bool header = false;       // the header chunk WA.exe wrote
    bool file = false;         // the file is WA.exe's with the live engine's body
    bool bytes = false;        // the whole file, byte for byte
    // The written file, played as wh-sim-replay plays it, passes every sync
    // point the live engine took.
    bool plays_back = false;
    std::string playback;
    std::optional<std::string> failure;
    std::string difference;
};

Outcome record(const wh::filesystem::GameFolder& folder, const std::vector<assets::Team>& teams,
               const std::vector<std::uint8_t>& bytes) {
    Outcome outcome;
    const auto file = wagame::parse(bytes);
    REQUIRE(file.has_value());
    const auto header = wagame::parse_header(file.value().header, file.value().container_format);
    REQUIRE(header.has_value());
    const auto& match = std::get<wagame::MatchSetup>(header.value().setup);
    auto expected = wh::match_setup::request_from_header(header.value(), {}, wh::testing::installed_builtin_schemes());
    REQUIRE(expected.has_value());
    wh::match_setup::LiveChoices choices;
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

    choices.map_thm = file.value().map_descriptor;
    choices.rolling_seed = match.seed;
    choices.blood_default = match.blood_level_default;
    choices.rope_knock_default = match.rope_pushes_worm_default;
    const auto live_request = wh::match_setup::live_request(choices, wh::testing::installed_builtin_schemes());
    REQUIRE(live_request.has_value());
    // The header WA.exe writes as the match starts, at the file's time.
    const wagame::Header created =
        wh::match_setup::header_from_request(live_request.value().request, header.value().prefix.times.back().time);
    const auto chunk = wagame::write_header(created);
    outcome.header = chunk.has_value() && chunk.value() == file.value().header;
    auto set_up = wh::match_setup::set_up_match(live_request.value().request, live_request.value().land, folder,
                                                wh::match_setup::GfxArchive::GFX);
    REQUIRE(set_up.has_value());

    const wh::protocol::commands::Stream stream =
        wagame::replay_stream(file.value().container_format, header.value().prefix);
    const auto body = wagame::decode_body(file.value().body, stream);
    REQUIRE(body.has_value());
    std::vector<sim::Command> recorded;

    for (const wagame::RecordedCommand& command : body.value()) {
        recorded.push_back(wh::match_engine::step_command(command.command));
    }

    if (recorded.empty()) {
        return outcome;
    }

    // Command 9 goes before the first step.
    const std::vector<std::vector<sim::Command>> steps = steps_of(std::span(recorded).subspan(1));

    RecordedInput input(steps);
    RecordedClock clock;
    EngineOptions options;
    options.clock = [&clock] { return clock.read(); };
    options.records = true;

    // The modules WA.exe found loaded are the recording machine's.
    if (recorded.size() > 1 && recorded[1].id == sim::MessageId::BLOB) {
        const sim::Command& blob = recorded[1];
        const auto length = static_cast<std::size_t>(blob.payload.at(1));
        for (std::size_t index = 0; index < length; ++index) {
            options.module_report.push_back(static_cast<std::uint8_t>(
                static_cast<std::uint32_t>(blob.payload.at(2 + (index / 4))) >> (8 * (index % 4))));
        }
    }

    std::size_t live_steps = 0;
    options.after_step = [&live_steps](const sim::MatchState& /*state*/, const TakenStep& taken) {
        if (!taken.replay) {
            ++live_steps;
        }
    };
    Engine live(std::move(set_up.value().built->state), set_up.value().start_checksum, options);
    std::vector<sim::Command> ours;
    std::size_t index = 0;

    // The last chunk is the release's 22, with no frame.
    while (index < steps.size() && std::ranges::any_of(steps[index], frame_end) &&
           live.phase() != EnginePhase::STOPPED) {
        live.display_frame(clock.expect(steps[index], live.timing_carry()) + 1);
        // The instant replays' steps between (not recorded), with a display
        // tick an engine frame, as a played recording has (message PRESENTATION once a
        // step).
        const std::size_t before = live_steps;
        for (std::size_t frames = 0; live_steps == before && frames < 5000; ++frames) {
            live.display_tick();
            static_cast<void>(live.frame(input));
        }

        if (live_steps == before) {
            outcome.failure = std::format("step {}: the engine took no live step", index);
            break;
        }

        std::ranges::move(live.take_recorded(), std::back_inserter(ours));

        if (!live.unported().empty()) {
            outcome.failure = std::format("step {}: wh-match-engine ran {}", index, live.unported().front());
            break;
        }

        if (!live.match().unported.parts.empty()) {
            outcome.failure = std::format("step {}: wh-sim ran {}", index, live.match().unported.parts.front());
            break;
        }

        ++index;
    }

    live.finish();
    std::ranges::move(live.take_recorded(), std::back_inserter(ours));
    outcome.steps = index;
    // The bytes, and the commands they decode to again (command 22 keeps
    // only its first word).
    const auto encoded_body = encode_recording(ours, stream);
    REQUIRE(encoded_body.has_value());
    const std::vector<std::uint8_t>& encoded = encoded_body.value();
    // The file: the map descriptor and the header WA.exe wrote, then the body.
    const auto written = write_recording(created, file.value().map_descriptor, ours);
    outcome.file =
        written.has_value() && written.value() == wagame::write({.container_format = wagame::NEWEST_FORMAT,
                                                                 .map_descriptor = file.value().map_descriptor,
                                                                 .header = file.value().header,
                                                                 .body = encoded});

    if (written) {
        const wh::match_engine::PlaybackResult played = play_file(folder, written.value());
        const auto syncs =
            static_cast<std::size_t>(std::ranges::count(ours, sim::MessageId::SYNC_CHECKSUM, &sim::Command::id));
        // Each sync point the playback takes needs its checksum written.
        outcome.plays_back =
            played.start_checked && played.finished && played.sync_checks == syncs && played.missing_checks == 0;
        outcome.playback = std::format("; played back {} steps, {} of {} sync points, {} missing, finished {}",
                                       played.steps, played.sync_checks, syncs, played.missing_checks, played.finished);
    }

    if (encoded == file.value().body) {
        outcome.commands = recorded.size();
        outcome.whole = true;
        outcome.bytes = outcome.file && written.value() == bytes;
        return outcome;
    }

    const auto again = wagame::decode_body(encoded, stream);
    REQUIRE(again.has_value());
    ours.clear();

    for (const wagame::RecordedCommand& command : again.value()) {
        ours.push_back(wh::match_engine::step_command(command.command));
    }

    // The sync checksums aside: wh-sim's own playback of these files
    // differs from the checksums they hold too; the commands around them
    // must still be WA.exe's.
    const auto differs = std::ranges::mismatch(ours, recorded, [](const sim::Command& a, const sim::Command& b) {
        if (a.id == sim::MessageId::SYNC_CHECKSUM && b.id == a.id && a.payload.size() == 2 && b.payload.size() == 2) {
            return a.payload[0] == b.payload[0];
        }

        return a == b;
    });
    const auto at = static_cast<std::size_t>(differs.in1 - ours.begin());
    outcome.commands = at;
    outcome.whole = differs.in1 == ours.end() && differs.in2 == recorded.end();

    if (!outcome.whole) {
        const std::size_t from = at > 6 ? at - 6 : 0;
        outcome.difference = std::format(
            "command {} of {} (WA.exe's {}): WA.exe recorded {}, the live engine {}", at, ours.size(), recorded.size(),
            describe(std::span(recorded).subspan(from, std::min<std::size_t>(recorded.size() - from, 10))),
            describe(std::span(ours).subspan(from, std::min<std::size_t>(ours.size() - from, 10))));
    }

    return outcome;
}

struct Floor {
    std::string_view name;
    std::size_t commands = 0;
    bool whole = false;
    bool bytes = false;
};

// The six offline matches with a body, and how much of each the live
// engine records as WA.exe did. 16.10.02 stops at the terrain undo's fill,
// the others where wh-sim's state has parted from the recording's.
constexpr std::array FLOORS{
    Floor{.name = "2026-07-02 16.10.02 [Offline] 3-UP, 2-UP.WAgame", .commands = 1876},
    Floor{.name = "2026-07-02 20.29.36 [Offline] 2-UP, 5-UP.WAgame", .commands = 335},
    Floor{.name = "2026-07-03 15.06.21 [Offline] 3-UP, 2-UP.WAgame", .commands = 327},
    Floor{.name = "2026-07-03 18.44.05 [Offline] 3-UP, 2-UP.WAgame", .commands = 109},
    Floor{.name = "2026-07-03 19.25.21 [Offline] 3-UP, 2-UP.WAgame", .commands = 1732},
    Floor{.name = "2026-07-03 22.34.53 [Offline] 2-UP, 3-UP.WAgame", .commands = 288, .whole = true},
};

}  // namespace

TEST_CASE("a live match records the commands WA.exe recorded of its offline matches", "[recording]") {
    const wh::filesystem::GameFolder folder(WA_GAME_DIR);
    const auto team_file = folder.read("User\\Teams\\WG.WGT");
    if (!folder.read("DATA\\Gfx\\Gfx.dir") || !team_file.has_value()) {
        SKIP("no installed game in " WA_GAME_DIR);
        return;
    }

    const auto store = assets::read_team_file(team_file.value());
    REQUIRE(store.has_value());

    // The listed matches only: the folder also holds the rounds a player
    // records there (wormhead --live's among them).
    for (const Floor& floor : FLOORS) {
        const std::filesystem::path path = folder.root() / "User" / "Games" / floor.name;
        INFO(floor.name);
        REQUIRE(std::filesystem::exists(path));
        const auto bytes = sim::testing::file_bytes(path);
        const auto file = wagame::parse(bytes);
        REQUIRE(file.has_value());
        const auto header = wagame::parse_header(file.value().header, file.value().container_format);
        REQUIRE(header.has_value());
        REQUIRE(header.value().prefix.logic_version == wh::match_setup::LIVE_LOGIC_VERSION);
        REQUIRE_FALSE(file.value().body.empty());
        const Outcome outcome = record(folder, store.value().file.teams, bytes);
        INFO(std::format("{} steps, {} commands alike, {}{}{}", outcome.steps, outcome.commands,
                         outcome.failure.value_or(""), outcome.difference, outcome.playback));
        // How far each file is alike now: wh-sim's own state parts from these
        // recordings' (see record), and the live engine's commands follow it.
        CHECK(outcome.header);
        CHECK(outcome.commands >= floor.commands);
        CHECK(outcome.whole == floor.whole);
        CHECK(outcome.file);
        CHECK(outcome.plays_back);
        CHECK(outcome.bytes == floor.bytes);
    }
}
