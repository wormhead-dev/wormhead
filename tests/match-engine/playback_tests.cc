// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::play_back on a match the test plays and records itself
// and, where they are, wh-sim's recorded parity matches: each match's steps
// written out as a replay body would carry them (command 9 first, a command 8
// after each sync point), played back from the recorded start, must pass
// every check; a changed checksum must be the first divergence.
#include <wh/match_engine/playback.hh>
#include <wh/protocol/wagame.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/recording/recording.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/own_recording.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace recording = wh::sim::recording;
namespace commands = wh::protocol::commands;
using wh::match_engine::Divergence;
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

// A recorded match the playback can take as it is: no state taken over
// between steps, no keys, and at least one sync point. The playback's display
// ticks once a step; a recording's ticks before format 7 are none, what they
// did coming in a step's snapshot, so a step without one has the same.
bool playable(const recording::Recording& match) {
    bool synced = false;

    for (const recording::Step& step : match.steps) {
        wh::sim::LocalInput keys = step.input;
        keys.display_ticks = wh::sim::LocalInput{}.display_ticks;

        if (step.before || !(keys == wh::sim::LocalInput{})) {
            return false;
        }

        synced = synced || step.sync.has_value();
    }

    return synced && match.start_checksum.has_value();
}

// The live match's state as WA.exe sets up its recording to play back: one
// of its newest container format, which decides the checks it makes.
std::optional<wh::sim::MatchState> played_state(const recording::Recording& match) {
    auto state = recording::starting_state(match);
    if (state) {
        state->settings.container_format = wh::protocol::wagame::NEWEST_FORMAT;
    }

    return state;
}

// The body: command 9, then each step's commands, a command 8 taken in the
// step after each sync point (its frame, its checksum).
std::vector<RecordedCommand> body_of(const recording::Recording& match, std::optional<std::size_t> spoil = {},
                                     std::int32_t frame_ahead = 0) {
    std::vector<RecordedCommand> body{
        recorded(commands::Id::START_CHECKSUM, {static_cast<std::int32_t>(match.start_checksum.value())})};
    std::optional<recording::SyncPoint> pending;
    std::size_t syncs = 0;

    for (const recording::Step& step : match.steps) {
        if (pending) {
            auto hash = static_cast<std::int32_t>(pending->hash);

            if (spoil && *spoil == syncs && frame_ahead == 0) {
                hash ^= 1;
            }

            auto frame = static_cast<std::int32_t>(pending->frame);

            if (spoil && *spoil == syncs) {
                frame += frame_ahead;
            }

            body.push_back(recorded(commands::Id::SYNC_CHECKSUM, {frame, hash}));
            ++syncs;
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

// The engine's commands WA.exe's pump takes between turns.
bool engine_command(commands::Id id) {
    switch (std::to_underlying(id)) {
    case 0:
    case 6:
    case 8:
    case 9:
    case 10:
    case 13:
    case 15:
    case 99:
    case 102:
    case 107:
    case 109:
    case 110:
    case 111:
    case 112:
    case 116:
    case 119:
        return true;
    default:
        return false;
    }
}

// The body an online machine records of the match without its peers'
// streams: the frames between turns (no team with a player has a worm in
// play when the step starts) are left out, their engine commands kept, and
// a command 0 marks each turn's end. Nothing when a step between turns
// carries anything else.
std::optional<std::vector<RecordedCommand>> own_frames_body_of(const std::vector<RecordedCommand>& body,
                                                               const std::vector<bool>& in_play) {
    std::vector<RecordedCommand> paced;
    std::size_t step = 0;
    bool turn_ended = false;

    for (const RecordedCommand& entry : body) {
        if (step >= in_play.size()) {
            return std::nullopt;
        }

        const bool frame = entry.command.id == commands::Id::FRAME_END;

        if (in_play[step]) {
            paced.push_back(entry);
            turn_ended = false;
        } else if (!frame) {
            if (!engine_command(entry.command.id)) {
                return std::nullopt;
            }

            paced.push_back(entry);
        } else if (!turn_ended) {
            paced.push_back(recorded(commands::Id{}, {}));
            turn_ended = true;
        }

        if (frame) {
            ++step;
        }
    }

    return paced;
}

// Long enough for a few turns and the frames between them.
constexpr std::size_t OWN_FRAMES = 6000;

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

// The test's own match, then every match recorded inside WA.exe where the
// recordings are.
std::vector<recording::Recording> matches() {
    std::vector<recording::Recording> found{own_match()};
    const auto folder = wh::testing::recordings_if_set();
    if (!folder) {
        return found;
    }

    for (const auto& path : wh::sim::testing::recordings_in(*folder)) {
        const auto bytes = wh::sim::testing::file_bytes(path);
        if (wh::sim::testing::pointer_file(bytes)) {
            continue;
        }

        auto decoded = recording::decode(bytes);
        REQUIRE(decoded.has_value());
        recording::Recording& played = found.emplace_back(std::move(decoded).value());
        played.origin.name = path.filename().string();
    }

    return found;
}

}  // namespace

TEST_CASE("a recorded match's own checksums pass its playback; a changed one is the divergence", "[playback]") {
    std::size_t played = 0;

    for (const recording::Recording& match : matches()) {
        if (!playable(match)) {
            continue;
        }

        INFO(match.origin.name);
        auto state = played_state(match);
        REQUIRE(state.has_value());
        const std::uint32_t start = match.start_checksum.value_or(0);
        const auto body = body_of(match);
        const auto result = wh::match_engine::play_back(state.value(), body, start);
        CHECK_FALSE(result.divergence.has_value());
        CHECK(result.missing_checks == 0);
        CHECK(result.start_checked);
        CHECK(result.sync_checks > 0);
        // The live machine's own command 8 follows the one written from its
        // sync point: WA.exe notes the second as spurious.
        CHECK(result.spurious_checks == result.sync_checks);
        CHECK(result.finished);
        CHECK(result.steps == match.steps.size());

        // An observer hears the steps, and the hook sees each step's end.
        struct Count final : wh::sim::MatchObserver {
            std::size_t events = 0;

            void on_event(const wh::sim::MatchEvent&) noexcept override { ++events; }
        } count;

        std::size_t hooked = 0;
        auto watched = played_state(match);
        REQUIRE(watched.has_value());
        const auto heard = wh::match_engine::play_back(
            watched.value(), body, start,
            {.observer = &count, .after_step = [&](const wh::sim::MatchState&) { ++hooked; }});
        CHECK(hooked == heard.steps);
        CHECK(count.events > 0);

        auto again = played_state(match);
        REQUIRE(again.has_value());
        const auto spoilt = wh::match_engine::play_back(again.value(), body_of(match, std::size_t{0}), start);
        REQUIRE(spoilt.divergence.has_value());
        CHECK(spoilt.divergence.value().kind == Divergence::Kind::SYNC_CHECKSUM);

        // A command 8 for another frame, from a machine whose counter ran
        // ahead, is compared with nothing (its checksum is not this frame's):
        // WA.exe notes it, and the match plays on. It takes the check that
        // was due, so the live machine's own command 8 after it is spurious.
        auto ahead = played_state(match);
        REQUIRE(ahead.has_value());
        const auto skipped = wh::match_engine::play_back(ahead.value(), body_of(match, std::size_t{0}, 61), start);
        CHECK(skipped.other_frame_checks == 1);
        CHECK(skipped.spurious_checks == result.spurious_checks);
        CHECK(result.other_frame_checks == 0);
        CHECK_FALSE(skipped.divergence.has_value());
        CHECK(skipped.missing_checks == 0);
        CHECK(skipped.sync_checks + 1 == result.sync_checks);

        // A start checksum the recording machine did not share: a command
        // 107 in its step with wh-sim's means the match's machines
        // disagreed; with another value it is wh-sim's divergence.
        for (const bool ours : {true, false}) {
            auto disputed_body = body;
            disputed_body.front() = recorded(commands::Id::START_CHECKSUM, {static_cast<std::int32_t>(start ^ 1)});
            const auto reported = static_cast<std::int32_t>(ours ? start : start ^ 2);
            disputed_body.insert(disputed_body.begin() + 1, recorded(commands::Id::CHECKSUM_DISAGREED, {reported, 0}));
            auto disputed = played_state(match);
            REQUIRE(disputed.has_value());
            const auto played_disputed = wh::match_engine::play_back(disputed.value(), disputed_body, start);
            CHECK(played_disputed.start_disputed == ours);
            CHECK(played_disputed.divergence.has_value() == !ours);

            if (!ours) {
                CHECK(played_disputed.divergence.value().kind == Divergence::Kind::START_CHECKSUM);
            }
        }

        ++played;
    }

    CHECK(played > 0);
}

TEST_CASE("a match recorded without the frames between turns plays with the engine running them", "[playback]") {
    std::size_t played = 0;

    for (const recording::Recording& match : matches()) {
        if (!playable(match)) {
            continue;
        }

        INFO(match.origin.name);
        const std::uint32_t start = match.start_checksum.value_or(0);
        const auto body = body_of(match);

        // Whether a team with a player has a worm in play as each step starts.
        auto state = played_state(match);
        REQUIRE(state.has_value());
        std::vector<bool> in_play{state.value().transient.active_teams.with_player != 0};
        const auto whole = wh::match_engine::play_back(
            state.value(), body, start, {.after_step = [&](const wh::sim::MatchState& after) {
                in_play.push_back(after.transient.active_teams.with_player != 0);
            }});
        const auto paced = own_frames_body_of(body, in_play);
        if (!paced || std::ranges::count(in_play, false) < 2) {
            continue;
        }

        auto again = played_state(match);
        REQUIRE(again.has_value());
        wh::match_engine::PlaybackOptions options;
        options.engine_frames = true;
        const auto result = wh::match_engine::play_back(again.value(), *paced, start, options);
        CHECK_FALSE(result.divergence.has_value());
        CHECK(result.missing_checks == 0);
        CHECK(result.start_checked);
        CHECK(result.sync_checks == whole.sync_checks);
        // The frames after the last recorded one are the engine's own, up to
        // the round's end.
        CHECK(result.steps <= whole.steps);
        ++played;
    }

    CHECK(played > 0);
}

namespace {

// A match the playback can take as it is: the test's own.
recording::Recording a_playable_match() {
    recording::Recording match = own_match();
    REQUIRE(playable(match));
    return match;
}

}  // namespace

TEST_CASE("the landscape's art adds its part to every checksum the playback compares", "[playback]") {
    const recording::Recording match = a_playable_match();
    const auto body = body_of(match);

    // A part of 0 changes nothing; any other is in wh-sim's checksums alone.
    for (const std::uint32_t art : {0U, 5U}) {
        CAPTURE(art);
        auto state = played_state(match);
        REQUIRE(state.has_value());
        std::size_t asked = 0;
        const auto result =
            wh::match_engine::play_back(state.value(), body, match.start_checksum.value(), {.art_checksum = [&] {
                                            ++asked;
                                            return art;
                                        }});
        CHECK(asked > 0);
        CHECK(result.divergence.has_value() == (art != 0));
    }
}

TEST_CASE("a command 8 for this frame before any sync point is a divergence", "[playback]") {
    const recording::Recording match = a_playable_match();
    auto state = played_state(match);
    REQUIRE(state.has_value());
    auto body = body_of(match);
    body.insert(body.begin() + 1,
                recorded(commands::Id::SYNC_CHECKSUM, {static_cast<std::int32_t>(state.value().data.frame.frame), 0}));
    const auto result = wh::match_engine::play_back(state.value(), body, match.start_checksum.value());
    REQUIRE(result.divergence.has_value());
    CHECK(result.divergence.value().kind == Divergence::Kind::NO_SYNC_POINT);
    CHECK(result.steps == 0);
}

TEST_CASE("a command 107 when the start checksums agreed changes nothing", "[playback]") {
    const recording::Recording match = a_playable_match();
    auto state = played_state(match);
    REQUIRE(state.has_value());
    auto body = body_of(match);
    const auto start = static_cast<std::int32_t>(match.start_checksum.value());
    body.insert(body.begin() + 1, recorded(commands::Id::CHECKSUM_DISAGREED, {start, 0}));
    const auto result = wh::match_engine::play_back(state.value(), body, match.start_checksum.value());
    CHECK_FALSE(result.divergence.has_value());
    CHECK(result.missing_checks == 0);
    CHECK(result.start_checked);
    CHECK_FALSE(result.start_disputed);
    CHECK(result.finished);
}

TEST_CASE("playback stops at its step limit", "[playback]") {
    const recording::Recording match = a_playable_match();
    REQUIRE(match.steps.size() > 3);
    auto state = played_state(match);
    REQUIRE(state.has_value());
    const auto result =
        wh::match_engine::play_back(state.value(), body_of(match), match.start_checksum.value(), {.max_steps = 3});
    CHECK(result.steps == 3);
    CHECK_FALSE(result.finished);
    CHECK_FALSE(result.divergence.has_value());
    CHECK(result.missing_checks == 0);
}

TEST_CASE("wh-sim's note of unported work stops playback unless it is asked to go on", "[playback]") {
    const recording::Recording match = a_playable_match();

    for (const bool stop : {true, false}) {
        CAPTURE(stop);
        auto state = played_state(match);
        REQUIRE(state.has_value());
        state.value().unported.note("a test's note");
        const auto result = wh::match_engine::play_back(state.value(), body_of(match), match.start_checksum.value(),
                                                        {.stop_at_unported = stop});
        CHECK(result.unported_step == std::optional<std::size_t>{0U});
        CHECK(result.unported == std::vector<std::string_view>{"a test's note"});
        CHECK(result.steps == (stop ? 1 : match.steps.size()));
        CHECK(result.finished == !stop);
    }
}

// As every recording WA.exe makes ends, with command 22 after its last frame.
TEST_CASE("a stream that ends inside a step plays its last commands in a step of their own", "[playback]") {
    const recording::Recording match = a_playable_match();
    auto state = played_state(match);
    REQUIRE(state.has_value());
    auto body = body_of(match);
    body.push_back(recorded(commands::Id{}, {}));
    const auto result = wh::match_engine::play_back(state.value(), body, match.start_checksum.value());
    CHECK_FALSE(result.divergence.has_value());
    CHECK(result.missing_checks == 0);
    CHECK(result.steps == match.steps.size() + 1);
    CHECK(result.finished);
}

TEST_CASE("a played peer's report ends its step there, and the rest is handed over again", "[playback]") {
    const recording::Recording match = a_playable_match();
    auto state = played_state(match);
    REQUIRE(state.has_value());
    state.value().settings.plays_recording = true;
    // The match's one machine: a report from a player past the match's
    // machines is not one.
    state.value().settings.participant_count = 1;
    // Player 0's report of kind 2 about player 0.
    const RecordedCommand report = recorded(commands::Id::BLOB, {0, 0x12, 2});

    // After frame 0: the match plays on to its end, one step more.
    auto body = body_of(match);
    const auto frame_end = std::ranges::find_if(
        body, [](const RecordedCommand& entry) { return entry.command.id == commands::Id::FRAME_END; });
    REQUIRE(frame_end != body.end());
    body.insert(std::next(frame_end), report);
    const auto result = wh::match_engine::play_back(state.value(), body, match.start_checksum.value());
    CHECK_FALSE(result.divergence.has_value());
    CHECK(result.missing_checks == 0);
    CHECK(result.steps == match.steps.size() + 1);
    CHECK(result.finished);

    // In frame 0 the rest's step makes the start's check due again, and its
    // frame command skips it. The start was checked, so it is not missing. The
    // match plays on to its end.
    auto early = played_state(match);
    REQUIRE(early.has_value());
    early.value().settings.plays_recording = true;
    early.value().settings.participant_count = 1;
    auto early_body = body_of(match);
    early_body.insert(early_body.begin() + 1, report);
    const auto skipped = wh::match_engine::play_back(early.value(), early_body, match.start_checksum.value());
    CHECK_FALSE(skipped.divergence.has_value());
    CHECK(skipped.start_checked);
    CHECK(skipped.missing_checks == 0);
    CHECK(skipped.sync_checks == result.sync_checks);
    CHECK(skipped.steps == match.steps.size() + 1);
    CHECK(skipped.finished);
}

TEST_CASE("a sync point's checksum that comes a frame late is counted, and the match plays to its end", "[playback]") {
    const recording::Recording match = a_playable_match();
    const auto is_sync = [](const RecordedCommand& entry) { return entry.command.id == commands::Id::SYNC_CHECKSUM; };
    const auto play = [&match](const std::vector<RecordedCommand>& body) {
        auto state = played_state(match);
        REQUIRE(state.has_value());
        return wh::match_engine::play_back(state.value(), body, match.start_checksum.value());
    };

    const auto on_time = body_of(match);
    const auto whole = play(on_time);
    REQUIRE(whole.sync_checks > 0);
    CHECK(whole.missing_checks == 0);

    // The first sync point's checksum, and the frame that ends without it.
    auto body = on_time;
    const auto first = std::ranges::find_if(body, is_sync);
    REQUIRE(first != body.end());
    const RecordedCommand checksum = *first;
    const auto frame_end = std::find_if(
        first, body.end(), [](const RecordedCommand& entry) { return entry.command.id == commands::Id::FRAME_END; });
    REQUIRE(frame_end != body.end());
    const auto kept = std::remove_if(first, frame_end, is_sync);
    const auto after = std::next(body.erase(kept, frame_end));

    SECTION("one that never comes") {
        const auto result = play(body);
        CHECK_FALSE(result.divergence.has_value());
        CHECK(result.missing_checks == 1);
        CHECK(result.late_checks == 0);
        CHECK(result.sync_checks + 1 == whole.sync_checks);
        CHECK(result.steps == whole.steps);
        CHECK(result.finished);
    }

    SECTION("a late one that is equal") {
        body.insert(after, checksum);
        const auto result = play(body);
        CHECK_FALSE(result.divergence.has_value());
        CHECK(result.missing_checks == 1);
        CHECK(result.late_checks == 1);
        CHECK(result.sync_checks + 1 == whole.sync_checks);
        CHECK(result.steps == whole.steps);
        CHECK(result.finished);
    }

    SECTION("a late one that differs") {
        RecordedCommand other = checksum;
        other.command.payload.set_word(1, other.command.payload.word(1) ^ 1);
        body.insert(after, other);
        const auto result = play(body);
        REQUIRE(result.divergence.has_value());
        CHECK(result.divergence.value().kind == Divergence::Kind::SYNC_CHECKSUM);
        CHECK(result.late_checks == 0);
    }
}

TEST_CASE("a peer's end of the match stops the playback once the round's end fades, before the stream's end",
          "[playback]") {
    const recording::Recording match = a_playable_match();
    auto state = played_state(match);
    REQUIRE(state.has_value());
    // A peer quits after the first frame, long before the first sync point.
    auto body = body_of(match);
    const auto frame_end = std::ranges::find_if(
        body, [](const RecordedCommand& entry) { return entry.command.id == commands::Id::FRAME_END; });
    REQUIRE(frame_end != body.end());
    body.insert(std::next(frame_end), recorded(commands::Id{22}, {1, 0}));
    const auto result = wh::match_engine::play_back(state.value(), body, match.start_checksum.value());
    CHECK_FALSE(result.divergence.has_value());
    CHECK(result.missing_checks == 0);
    CHECK(result.finished);
    CHECK(result.steps < match.steps.size());
}
