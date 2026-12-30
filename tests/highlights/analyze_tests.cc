// SPDX-License-Identifier: GPL-3.0-or-later
// wh::highlights::analyze on a match the test sets up and records itself and
// on the matches recorded inside WA.exe, written out as a replay's body
// (command 9 first, a command 8 after each sync point) and played back from
// the recorded start: the analysis sees what a Recorder sees stepping the
// match itself, and the caller's own observer and after_step still hear
// everything. And on players' replays
// (WH_REPLAYS_DIR), each played from the match WA.exe set up for it (the
// recordings in setup/).
#include <recorded_match.hh>

#include <wh/highlights/analyze.hh>
#include <wh/highlights/find_moments.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/match_observer.hh>
#include <wh/sim/recording/recording.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/own_recording.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace highlights = wh::highlights;
namespace recording = wh::sim::recording;
namespace commands = wh::protocol::commands;
using wh::protocol::wagame::RecordedCommand;

namespace {

RecordedCommand recorded(commands::Id id, std::initializer_list<std::int32_t> words) {
    RecordedCommand made;
    made.command.id = id;
    std::size_t index = 0;

    for (const std::int32_t word : words) {
        made.command.payload.set_word(index++, word);
    }

    made.command.payload_size = static_cast<std::uint32_t>(4 * words.size());
    return made;
}

RecordedCommand recorded(const wh::sim::Command& command) {
    RecordedCommand made;
    made.command.id = static_cast<commands::Id>(command.id);

    for (std::size_t index = 0; index < command.payload.size(); ++index) {
        made.command.payload.set_word(index, command.payload[index]);
    }

    made.command.payload_size = static_cast<std::uint32_t>(command.size);
    return made;
}

std::vector<RecordedCommand> body_of(const recording::Recording& match) {
    std::vector<RecordedCommand> body{
        recorded(commands::Id::START_CHECKSUM, {static_cast<std::int32_t>(match.start_checksum.value())})};
    std::optional<recording::SyncPoint> pending;

    for (const recording::Step& step : match.steps) {
        if (pending) {
            body.push_back(recorded(commands::Id::SYNC_CHECKSUM, {static_cast<std::int32_t>(pending->frame),
                                                                  static_cast<std::int32_t>(pending->hash)}));
            pending.reset();
        }

        for (const wh::sim::Command& command : step.commands) {
            body.push_back(recorded(command));
        }

        if (step.sync) {
            pending = step.sync;
        }
    }

    return body;
}

// Counts what it hears.
class Counting final : public wh::sim::MatchObserver {
public:
    void delivered(wh::sim::ObjectId, const wh::sim::Message&) noexcept override { ++deliveries; }

    void on_event(const wh::sim::MatchEvent&) noexcept override { ++events; }

    void pushed(const wh::sim::Command&) noexcept override { ++pushes; }

    std::size_t deliveries = 0;
    std::size_t events = 0;
    std::size_t pushes = 0;
};

constexpr std::size_t OWN_FRAMES = 1500;

// A match set up from a game folder the test writes, its worms walking and
// firing, and recorded. Recorded once: every test plays the same.
const recording::Recording& own_match() {
    static const recording::Recording RECORDED_MATCH = [] {
        const wh::testing::SyntheticMatch set_up;
        return wh::testing::recorded_turns(set_up.built->state, set_up.built->settings, set_up.start_checksum,
                                           OWN_FRAMES);
    }();
    return RECORDED_MATCH;
}

recording::Recording bazooka_hit() {
    auto match = recording::decode(wh::sim::testing::file_bytes(wh::testing::recordings() / "bazooka-hit.wasim"));
    REQUIRE(match.has_value());
    return std::move(match).value();
}

// The player's replay `name` analysed to its end, from the match WA.exe set
// up for it.
highlights::Analysis replay_analysed(std::string_view name) {
    namespace wagame = wh::protocol::wagame;
    const auto recorded =
        wh::sim::testing::file_bytes(wh::testing::recordings() / "setup" / (std::string(name) + ".wasim"));
    if (wh::sim::testing::pointer_file(recorded)) {
        // A folder checked out without its large files.
        const std::string pointer = std::string(name) + ".wasim is a Git LFS pointer file";
        if (WH_DATASETS_REQUIRED) {
            FAIL(pointer);
        }

        SKIP(pointer);
    }

    const auto decoded = recording::decode(recorded);
    REQUIRE(decoded.has_value());
    const recording::Recording& match = decoded.value();
    REQUIRE(match.start_checksum.has_value());
    auto state = recording::starting_state(match);
    REQUIRE(state.has_value());
    const auto bytes = wh::sim::testing::file_bytes(wh::testing::replays() / (std::string(name) + ".WAgame"));
    const auto file = wagame::parse(bytes);
    REQUIRE(file.has_value());
    const auto summary = wagame::summarize(file->header, file->container_format);
    REQUIRE(summary.has_value());
    const auto commands = wagame::decode_body(file->body, wagame::replay_stream(file->container_format, *summary));
    REQUIRE(commands.has_value());
    const wh::match_engine::PlaybackOptions options{.engine_frames =
                                                        wagame::engine_runs_frames(file->container_format, *summary)};
    highlights::Analysis analysis =
        highlights::analyze(state.value(), *commands, match.start_checksum.value(), options);
    REQUIRE(analysis.playback.finished);
    REQUIRE_FALSE(analysis.playback.divergence.has_value());
    REQUIRE(analysis.playback.missing_checks == 0);
    return analysis;
}

}  // namespace

TEST_CASE("a match the test records, played back, sees what stepping it sees", "[analyze]") {
    const recording::Recording& match = own_match();
    REQUIRE(highlights::testing::playable(match));
    auto state = recording::starting_state(match);
    REQUIRE(state.has_value());

    Counting counting;
    std::size_t steps_heard = 0;
    const wh::match_engine::PlaybackOptions options{.observer = &counting,
                                                    .after_step = [&](const wh::sim::MatchState&) { ++steps_heard; }};
    const highlights::Analysis analysis =
        highlights::analyze(state.value(), body_of(match), match.start_checksum.value(), options);

    CHECK(analysis.playback.finished);
    CHECK_FALSE(analysis.playback.divergence.has_value());
    CHECK(analysis.playback.missing_checks == 0);
    CHECK(analysis.facts == highlights::testing::facts_of(match));
    CHECK(analysis.moments == highlights::find_moments(analysis.facts));
    CHECK(analysis.facts.steps == OWN_FRAMES);
    CHECK(steps_heard == analysis.facts.steps);
    CHECK(counting.deliveries > 0);
    CHECK(counting.events > 0);
    CHECK(counting.pushes > 0);

    // Without an observer of the caller's own it plays the same.
    auto again = recording::starting_state(match);
    REQUIRE(again.has_value());
    const highlights::Analysis alone = highlights::analyze(again.value(), body_of(match), match.start_checksum.value());
    CHECK(alone.playback.finished);
    CHECK(alone.facts == analysis.facts);
}

TEST_CASE("a recorded match played back sees what stepping it sees", "[analyze]") {
    const recording::Recording match = bazooka_hit();
    REQUIRE(highlights::testing::playable(match));
    auto state = recording::starting_state(match);
    REQUIRE(state.has_value());
    const auto body = body_of(match);

    Counting counting;
    std::size_t steps_heard = 0;
    const wh::match_engine::PlaybackOptions options{.observer = &counting,
                                                    .after_step = [&](const wh::sim::MatchState&) { ++steps_heard; }};
    const highlights::Analysis analysis =
        highlights::analyze(state.value(), body, match.start_checksum.value(), options);

    CHECK(analysis.playback.finished);
    CHECK_FALSE(analysis.playback.divergence.has_value());
    CHECK(analysis.playback.missing_checks == 0);
    CHECK(analysis.facts == highlights::testing::facts_of(match));
    CHECK(analysis.moments == highlights::find_moments(analysis.facts));
    CHECK(analysis.moments.shots.size() == 1);
    CHECK(steps_heard == analysis.facts.steps);
    CHECK(counting.deliveries > 0);
    CHECK(counting.events > 0);
    CHECK(counting.pushes > 0);
}

TEST_CASE("an analysis without an observer of its own plays the same", "[analyze]") {
    const recording::Recording match = bazooka_hit();
    auto state = recording::starting_state(match);
    REQUIRE(state.has_value());

    const highlights::Analysis analysis =
        highlights::analyze(state.value(), body_of(match), match.start_checksum.value());

    CHECK(analysis.playback.finished);
    CHECK(analysis.facts == highlights::testing::facts_of(match));
}

TEST_CASE("a player's replay: its one kill is its grenade's, and the match's one busy stretch", "[analyze][replay]") {
    const highlights::Analysis analysis = replay_analysed("league-game-237246-1");
    const highlights::Facts& facts = analysis.facts;
    const highlights::Moments& moments = analysis.moments;

    CHECK(facts.team_count == 2);
    CHECK(facts.turns.size() == 66);
    REQUIRE(facts.deaths.size() == 1);
    CHECK(facts.deaths.front().killer_team == 1);
    CHECK(std::ranges::none_of(facts.hits, &highlights::Hit::after_turn));

    // The last turn's grenade: thrown far, one bounce, the hit that kills.
    REQUIRE(moments.shots.size() == 15);
    const highlights::Moment<highlights::Shot>& best = moments.shots.front();
    CHECK(best.turn == 66);
    CHECK(best.team == 1);
    CHECK(best.what.weapon == wh::ids::Weapon::GRENADE);
    CHECK(best.what.damage == 11);
    CHECK(best.what.kills == 1);
    CHECK(best.what.bounces == 1);
    CHECK(best.from < facts.deaths.front().step);
    CHECK(best.to >= facts.deaths.front().step);
    CHECK(std::ranges::all_of(std::next(moments.shots.begin()), moments.shots.end(),
                              [](const highlights::Moment<highlights::Shot>& shot) { return shot.what.kills == 0; }));
    CHECK(moments.turns.empty());
    CHECK(moments.rope_stunts.empty());
    REQUIRE(moments.busy_stretches.size() == 1);
    CHECK(moments.busy_stretches.front().what.deaths == 1);
    CHECK(moments.busy_stretches.front().turn == 66);
}

TEST_CASE("a player's rope game: worms left hanging between turns, each run still one turn's", "[analyze][replay]") {
    const highlights::Analysis analysis = replay_analysed("league-game-248776-1");
    const highlights::Facts& facts = analysis.facts;

    CHECK(facts.team_count == 3);
    CHECK(facts.turns.size() == 34);
    CHECK(facts.rope_runs.size() == 44);
    CHECK(std::ranges::all_of(facts.rope_runs, [&](const highlights::RopeRun& run) {
        const auto next = std::ranges::upper_bound(facts.turns, run.start, {}, &highlights::TurnStart::step);
        return next != facts.turns.begin() && std::prev(next)->team == run.team &&
               (next == facts.turns.end() || run.end < next->step) && run.attachments >= 1;
    }));
    // The longest takes a turn's time, not minutes of other teams' turns.
    constexpr std::size_t LONGEST = 45 * highlights::STEPS_PER_SECOND;
    CHECK(std::ranges::all_of(facts.rope_runs,
                              [](const highlights::RopeRun& run) { return run.end - run.start <= LONGEST; }));

    // Nothing was shot: its moments are its rope stunts, the longest first.
    const highlights::Moments& moments = analysis.moments;
    CHECK(moments.shots.empty());
    CHECK(moments.turns.empty());
    CHECK(moments.busy_stretches.empty());
    REQUIRE(moments.rope_stunts.size() == 38);
    CHECK(moments.rope_stunts.front().what.attachments == 48);
    CHECK(moments.rope_stunts.front().to - moments.rope_stunts.front().from <= LONGEST);
}
