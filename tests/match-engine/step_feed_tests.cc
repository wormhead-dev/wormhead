// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::StepFeed: a recording's stream cut into the engine's steps,
// as recorded or with the engine running the frames between turns.
#include <wh/match_engine/step_feed.hh>
#include <wh/protocol/commands.hh>
#include <wh/sim/command.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

using wh::match_engine::FedStep;
using wh::match_engine::StepFeed;
using wh::protocol::commands::Id;
using wh::protocol::wagame::RecordedCommand;

namespace {

RecordedCommand command(std::uint8_t id, std::size_t offset, std::optional<std::int32_t> first_word = std::nullopt) {
    RecordedCommand recorded;
    recorded.offset = offset;
    recorded.command.id = static_cast<Id>(id);

    if (first_word) {
        recorded.command.payload.set_word(0, *first_word);
        recorded.command.payload_size = 4;
    }

    return recorded;
}

std::vector<std::uint8_t> ids(const FedStep& step) {
    std::vector<std::uint8_t> out;

    for (const auto& fed : step.commands) {
        out.push_back(static_cast<std::uint8_t>(fed.command.id));
    }

    return out;
}

// A match with its manager, a team with a player's worm in play or not.
std::unique_ptr<wh::sim::MatchState> match(bool in_play) {
    auto state = std::make_unique<wh::sim::MatchState>();
    state->objects.add_root(wh::sim::Manager{});
    state->transient.active_teams.with_player = in_play ? 1 : 0;
    return state;
}

// The next step the engine plays at `frame`, a worm in play or not: played
// whole, every command taken.
std::vector<std::uint8_t> next_step(StepFeed& feed, wh::sim::MatchState& state, std::uint32_t frame, bool in_play) {
    state.data.frame.frame = frame;
    state.transient.active_teams.with_player = in_play ? 1 : 0;
    const auto fed = feed.next(state);
    REQUIRE(fed.has_value());
    CHECK(fed.value().framed);
    std::vector<std::uint8_t> step = ids(fed.value());
    feed.took(step.size());
    return step;
}

}  // namespace

TEST_CASE("a recorded stream is cut after each frame command", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(9, 0, 7), command(2, 8), command(30, 9), command(2, 12),
                                              command(8, 13, 2)};
    StepFeed feed(stream, false);
    auto state = match(true);
    const auto first = feed.next(*state);
    REQUIRE(first.has_value());
    CHECK(ids(first.value()) == std::vector<std::uint8_t>{9, 2});
    CHECK(first.value().framed);
    feed.took(2);
    const auto second = feed.next(*state);
    REQUIRE(second.has_value());
    CHECK(ids(second.value()) == std::vector<std::uint8_t>{30, 2});
    CHECK(second.value().commands.front().offset == 9);
    CHECK_FALSE(feed.played_through());
    feed.took(2);
    // What follows the last frame command is a step with no frame command.
    const auto last = feed.next(*state);
    REQUIRE(last.has_value());
    CHECK(ids(last.value()) == std::vector<std::uint8_t>{8});
    CHECK_FALSE(last.value().framed);
    CHECK(feed.played_through());
    CHECK_FALSE(feed.next(*state).has_value());
}

TEST_CASE("a stream that ends on its frame command has no step after it", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(9, 0, 7), command(2, 8)};
    StepFeed feed(stream, false);
    auto state = match(true);
    CHECK(feed.read_to() == 0);
    CHECK(next_step(feed, *state, 0, true) == std::vector<std::uint8_t>{9, 2});
    CHECK(feed.read_to() == 2);
    CHECK(feed.played_through());
    CHECK_FALSE(feed.next(*state).has_value());
}

TEST_CASE("a recorded command is handed to wh-sim's step as its id, its words and its byte count", "[step-feed]") {
    wh::protocol::commands::Command recorded{.id = static_cast<Id>(30), .payload = {}, .payload_size = 6};
    recorded.payload.set_word(0, -2);
    recorded.payload.set_word(1, 0x1234);
    const wh::sim::Command step = wh::match_engine::step_command(recorded);
    CHECK(step.id == wh::sim::MessageId{30});
    CHECK(step.size == 6);
    CHECK(step.payload == std::vector<std::int32_t>{-2, 0x1234});
    CHECK(wh::match_engine::step_command({.id = Id::FRAME_END, .payload = {}, .payload_size = 0}).payload.empty());
}

TEST_CASE("the commands after a peer's report wait for the next step, handed over again", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(112, 0), command(30, 4), command(2, 8), command(2, 9)};
    StepFeed feed(stream, false);
    auto state = match(true);
    const auto first = feed.next(*state);
    REQUIRE(first.has_value());
    CHECK(ids(first.value()) == std::vector<std::uint8_t>{112, 30, 2});
    feed.took(1);
    const auto rest = feed.next(*state);
    REQUIRE(rest.has_value());
    CHECK(ids(rest.value()) == std::vector<std::uint8_t>{30, 2});
    CHECK(rest.value().commands.front().again);
    feed.took(2);
    const auto next = feed.next(*state);
    REQUIRE(next.has_value());
    CHECK(ids(next.value()) == std::vector<std::uint8_t>{2});
    CHECK_FALSE(next.value().commands.front().again);
}

TEST_CASE("a peer's report in the stream's last step leaves the rest for one more step", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(2, 0), command(112, 1), command(22, 5)};
    StepFeed feed(stream, false);
    auto state = match(true);
    REQUIRE(feed.next(*state).has_value());
    feed.took(1);
    const auto last = feed.next(*state);
    REQUIRE(last.has_value());
    CHECK(ids(last.value()) == std::vector<std::uint8_t>{112, 22});
    CHECK_FALSE(last.value().framed);
    feed.took(1);
    const auto rest = feed.next(*state);
    REQUIRE(rest.has_value());
    CHECK(ids(rest.value()) == std::vector<std::uint8_t>{22});
    CHECK(rest.value().commands.front().again);
    CHECK_FALSE(rest.value().framed);
    feed.took(1);
    CHECK_FALSE(feed.next(*state).has_value());
}

TEST_CASE("a turn's frames come from the recording, the frames between turns from the engine", "[step-feed]") {
    // A turn's frame, its end (0), then a sync point for frame 3 and the next
    // turn's frame.
    const std::vector<RecordedCommand> stream{command(30, 0),   command(2, 4),   command(0, 5),
                                              command(8, 6, 3), command(31, 14), command(2, 18)};
    StepFeed feed(stream, true);
    auto state = match(true);
    state->data.frame.frame = 0;
    const auto turn = feed.next(*state);
    REQUIRE(turn.has_value());
    CHECK(ids(turn.value()) == std::vector<std::uint8_t>{30, 2});
    feed.took(2);
    state->data.frame.frame = 1;
    // The turn ends: the engine frames up to the frame the 8 names, then
    // takes the 0.
    const auto ended = feed.next(*state);
    REQUIRE(ended.has_value());
    CHECK(ids(ended.value()) == std::vector<std::uint8_t>{2});
    feed.took(1);
    state->transient.active_teams.with_player = 0;
    state->data.frame.frame = 2;
    const auto zero = feed.next(*state);
    REQUIRE(zero.has_value());
    CHECK(ids(zero.value()) == std::vector<std::uint8_t>{0, 2});
    feed.took(2);
    // Between turns: the 8 waits for its frame, and the engine frames.
    state->data.frame.frame = 2;
    const auto waiting = feed.next(*state);
    REQUIRE(waiting.has_value());
    CHECK(ids(waiting.value()) == std::vector<std::uint8_t>{2});
    feed.took(1);
    state->data.frame.frame = 3;
    const auto synced = feed.next(*state);
    REQUIRE(synced.has_value());
    CHECK(ids(synced.value()) == std::vector<std::uint8_t>{8, 2});
    feed.took(2);
    // The next turn's commands wait for a worm in play.
    state->data.frame.frame = 4;
    const auto idle = feed.next(*state);
    REQUIRE(idle.has_value());
    CHECK(ids(idle.value()) == std::vector<std::uint8_t>{2});
    feed.took(1);
    state->transient.active_teams.with_player = 1;
    const auto next_turn = feed.next(*state);
    REQUIRE(next_turn.has_value());
    CHECK(ids(next_turn.value()) == std::vector<std::uint8_t>{31, 2});
    feed.took(2);
    CHECK(feed.played_through());
    CHECK_FALSE(feed.next(*state).has_value());
}

TEST_CASE("the frames the last step's commands 0 queued come before the engine's own", "[step-feed]") {
    // Between turns: a chat line, then the next turn's frame.
    const std::vector<RecordedCommand> stream{command(15, 0, 0), command(30, 1), command(2, 2)};
    StepFeed feed(stream, true);
    auto state = match(false);
    // A surrender ended the turn before the step's 0 (sim::EngineFrames).
    state->transient.engine_frames = {.own = -1, .queued = 1};
    CHECK(next_step(feed, *state, 7, false) == std::vector<std::uint8_t>{2});
    CHECK(state->transient.engine_frames == wh::sim::EngineFrames{.own = -2, .queued = 0});
    CHECK(next_step(feed, *state, 8, false) == std::vector<std::uint8_t>{15, 2});
    CHECK(state->transient.engine_frames.own == -3);
    CHECK(next_step(feed, *state, 9, false) == std::vector<std::uint8_t>{2});
    // A turn's pump starts the count again; the frame left in the queue
    // comes first.
    CHECK(next_step(feed, *state, 10, true) == std::vector<std::uint8_t>{2});
    CHECK(state->transient.engine_frames.own == 0);
    CHECK(next_step(feed, *state, 11, true) == std::vector<std::uint8_t>{30, 2});
    // A recording played as recorded has no engine's queue: what the 0s
    // queued is dropped.
    StepFeed recorded(stream, false);
    state->transient.engine_frames.queued = 2;
    const auto first = recorded.next(*state);
    REQUIRE(first.has_value());
    CHECK(ids(first.value()) == std::vector<std::uint8_t>{15, 30, 2});
    CHECK(state->transient.engine_frames.queued == 0);
}

TEST_CASE("between turns the manager's falling drop announces itself in the next step", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(31, 0), command(2, 4)};
    StepFeed feed(stream, true);
    auto state = match(false);
    state->settings.plays_recording = true;
    state->settings.recorded_online = true;
    auto& turn = state->objects.get<wh::sim::Manager>(state->objects.root()).turn;
    turn.drop_falling = 1;
    turn.drop_announced = 1;
    const auto own = feed.next(*state);
    REQUIRE(own.has_value());
    CHECK(ids(own.value()) == std::vector<std::uint8_t>{2});
    CHECK(state->transient.announce_pending == 1);
    // Recorded offline, the manager queues command 23 before the frame.
    turn.drop_announced = 1;
    state->settings.recorded_online = false;
    feed.took(1);
    const auto queued = feed.next(*state);
    REQUIRE(queued.has_value());
    CHECK(ids(queued.value()) == std::vector<std::uint8_t>{23, 2});
}

TEST_CASE("after the round's end the engine's own frames end playback", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(2, 0), command(30, 1), command(2, 2)};
    StepFeed feed(stream, true);
    auto state = match(false);
    state->objects.get<wh::sim::Manager>(state->objects.root()).turn.round_over = 1;
    // The recording's 2 is not an engine command between turns: nothing is
    // taken, and with the round over playback ends.
    CHECK_FALSE(feed.next(*state).has_value());
    CHECK_FALSE(feed.played_through());
    CHECK_FALSE(feed.next(*state).has_value());
}

TEST_CASE("a command 12 that is no player quitting is handed over as it is", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(12, 4, 3), command(2, 12)};
    StepFeed feed(stream, false);
    auto state = match(true);
    CHECK(next_step(feed, *state, 0, true) == std::vector<std::uint8_t>{12, 2});
}

TEST_CASE("a command 12 the pump reads as a player quitting is handed over as command 119", "[step-feed]") {
    RecordedCommand quit = command(12, 4, 0x02002745);
    quit.command.payload.set_word(1, 32);
    quit.command.payload_size = 8;
    const std::vector<RecordedCommand> stream{quit, command(2, 12)};
    auto state = match(true);
    state->settings.container_format = 20;
    state->settings.participant_count = 3;
    state->transient.presence.host = 0;
    state->setup.participant_builds_57_to_72[0] = 1;
    StepFeed feed(stream, false);
    const auto step = feed.next(*state);
    REQUIRE(step.has_value());
    CHECK(ids(step.value()) == std::vector<std::uint8_t>{119, 2});
    const auto& read = step.value().commands.front();
    CHECK(read.offset == 4);
    CHECK(read.command.payload.word(0) == 2);
    CHECK(read.command.payload.word(1) == 0x2745);
    CHECK(read.command.payload_size == 8);
    // Between turns the pump hands it over as one of the engine's commands.
    StepFeed own(stream, true);
    auto between = match(false);
    between->settings = state->settings;
    between->transient.presence.host = 0;
    between->setup.participant_builds_57_to_72[0] = 1;
    const auto first = own.next(*between);
    REQUIRE(first.has_value());
    CHECK(ids(first.value()) == std::vector<std::uint8_t>{119, 2});
}

TEST_CASE("the chat lines after the stream's last frame are handed over between turns", "[step-feed]") {
    // The last turn's frame, then what the players sent after it and the
    // recording's command 22.
    const std::vector<RecordedCommand> stream{command(30, 0),    command(2, 1), command(0, 2),
                                              command(15, 3, 0), command(6, 4), command(22, 5, 3)};
    StepFeed feed(stream, true);
    auto state = match(true);
    const auto turn = feed.next(*state);
    REQUIRE(turn.has_value());
    CHECK(ids(turn.value()) == std::vector<std::uint8_t>{30, 2});
    feed.took(2);
    CHECK(feed.played_through());
    // The round over: the engine's commands go with its own frame; the 22
    // is not one of them, and playback ends.
    state->transient.active_teams.with_player = 0;
    state->objects.get<wh::sim::Manager>(state->objects.root()).turn.round_over = 1;
    const auto after = feed.next(*state);
    REQUIRE(after.has_value());
    CHECK(ids(after.value()) == std::vector<std::uint8_t>{0, 15, 6, 2});
    CHECK(after.value().framed);
    feed.took(4);
    CHECK_FALSE(feed.next(*state).has_value());
}

TEST_CASE("past the stream's last frame the engine's own frames go on until a turn takes the rest", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(30, 0), command(2, 1), command(15, 2, 1), command(22, 3, 3)};
    StepFeed feed(stream, true);
    auto state = match(true);
    CHECK(next_step(feed, *state, 1, true) == std::vector<std::uint8_t>{30, 2});
    // Between turns with the round still on: the chat line and a frame, then
    // frames of the engine's own; the 22 waits for a turn.
    CHECK(next_step(feed, *state, 2, false) == std::vector<std::uint8_t>{15, 2});
    CHECK(next_step(feed, *state, 3, false) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 4, true) == std::vector<std::uint8_t>{22});
    CHECK_FALSE(feed.next(*state).has_value());
}

TEST_CASE("a turn's pump past the stream's last frame hands over the rest as a step", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(30, 0), command(2, 1), command(15, 2, 1), command(22, 3, 3)};
    StepFeed feed(stream, true);
    auto state = match(true);
    REQUIRE(feed.next(*state).has_value());
    feed.took(2);
    const auto rest = feed.next(*state);
    REQUIRE(rest.has_value());
    CHECK(ids(rest.value()) == std::vector<std::uint8_t>{15, 22});
    CHECK(rest.value().framed);
    // The step took the chat line alone: the 22 is the next step's, though
    // the stream is read to its end.
    feed.took(1);
    const auto left = feed.next(*state);
    REQUIRE(left.has_value());
    CHECK(ids(left.value()) == std::vector<std::uint8_t>{22});
    feed.took(1);
    CHECK_FALSE(feed.next(*state).has_value());
    // A patched executable's report alone after the last frame: nothing.
    const std::vector<RecordedCommand> report{command(30, 0), command(2, 1), command(103, 2)};
    StepFeed reported(report, true);
    REQUIRE(reported.next(*state).has_value());
    reported.took(2);
    CHECK_FALSE(reported.next(*state).has_value());
}

// The replay dataset's command tails, as the engine's steps cut them
// (frames and worms in play as wh-sim played them).

TEST_CASE("league-game-258-1: a turn that opens on its own 0 is a step without a frame command", "[step-feed]") {
    // Between turns the players chat; the next turn's machine sends a 43 and
    // ends its turn at once, and the frame command after the 0 names no frame.
    const std::vector<RecordedCommand> stream{command(0, 0),     command(15, 1, 0), command(15, 2, 2),
                                              command(15, 3, 3), command(15, 4, 2), command(43, 5, 1),
                                              command(0, 6),     command(2, 7),     command(2, 8)};
    StepFeed feed(stream, true);
    auto state = match(false);
    CHECK(next_step(feed, *state, 21993, false) == std::vector<std::uint8_t>{0, 15, 15, 15, 15, 2});
    CHECK(next_step(feed, *state, 22294, true) == std::vector<std::uint8_t>{43, 0});
    CHECK(next_step(feed, *state, 22295, true) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 22296, true) == std::vector<std::uint8_t>{2});
    CHECK_FALSE(feed.next(*state).has_value());
    CHECK(feed.played_through());
}

TEST_CASE("league-game-52672-1: a turn's 0 mid-stream and the recording's 22 after its last frame", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(2, 0), command(0, 1), command(2, 2),
                                              command(2, 3), command(2, 4), command(22, 5, 1)};
    StepFeed feed(stream, true);
    auto state = match(true);
    CHECK(next_step(feed, *state, 14950, true) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 14951, true) == std::vector<std::uint8_t>{0});
    CHECK(next_step(feed, *state, 14952, true) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 15053, true) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 15054, true) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 15055, true) == std::vector<std::uint8_t>{22});
    CHECK_FALSE(feed.next(*state).has_value());
}

TEST_CASE("league-game-42311-2: the stream ends in a turn on its 0 and the recording's 22", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(2, 0),     command(2, 1), command(13, 2, 1),
                                              command(43, 3, 1), command(0, 4), command(22, 5, 0)};
    StepFeed feed(stream, true);
    auto state = match(true);
    CHECK(next_step(feed, *state, 15663, true) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 15664, true) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 15665, true) == std::vector<std::uint8_t>{13, 43, 0});
    CHECK(next_step(feed, *state, 15666, true) == std::vector<std::uint8_t>{22});
    CHECK_FALSE(feed.next(*state).has_value());
}

TEST_CASE("league-game-262-1: the players' last chat lines go with the engine's own frame", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(2, 0),  command(0, 1), command(15, 2),
                                              command(15, 3), command(6, 4), command(22, 5, 3)};
    StepFeed feed(stream, true);
    auto state = match(true);
    CHECK(next_step(feed, *state, 30789, true) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 30790, false) == std::vector<std::uint8_t>{0, 15, 15, 6, 2});
    // The 22 is not the engine's: the engine's own frames go on until the
    // round is over, and playback ends.
    CHECK(next_step(feed, *state, 30791, false) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 31606, false) == std::vector<std::uint8_t>{2});
    state->objects.get<wh::sim::Manager>(state->objects.root()).turn.round_over = 1;
    CHECK_FALSE(feed.next(*state).has_value());
    CHECK(feed.played_through());
}

TEST_CASE("league-game-10303-1: the next turn takes a team's surrender left after the last frame", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(2, 0),     command(0, 1),     command(15, 2, 1),
                                              command(15, 3, 0), command(15, 4, 0), command(43, 5, 2),
                                              command(0, 6),     command(22, 7, 0)};
    StepFeed feed(stream, true);
    auto state = match(true);
    CHECK(next_step(feed, *state, 10013, true) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 10014, false) == std::vector<std::uint8_t>{0, 15, 15, 15, 2});
    // The 43 is a turn's: the engine's own frames go on until one begins.
    CHECK(next_step(feed, *state, 10015, false) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 10532, true) == std::vector<std::uint8_t>{43, 0});
    CHECK(next_step(feed, *state, 10533, false) == std::vector<std::uint8_t>{2});
    state->objects.get<wh::sim::Manager>(state->objects.root()).turn.round_over = 1;
    CHECK_FALSE(feed.next(*state).has_value());
}

TEST_CASE("a command 108 ends a turn's frame as command 2 does", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(30, 0), command(108, 1), command(31, 2), command(2, 3)};
    StepFeed feed(stream, true);
    auto state = match(true);
    CHECK(next_step(feed, *state, 0, true) == std::vector<std::uint8_t>{30, 108});
    CHECK(next_step(feed, *state, 1, true) == std::vector<std::uint8_t>{31, 2});
}

TEST_CASE("between turns the pump hands over every engine command and stops at a turn's", "[step-feed]") {
    const std::vector<std::uint8_t> engine{9, 10, 13, 99, 102, 107, 109, 110, 111, 112, 116};
    std::vector<RecordedCommand> stream;
    stream.reserve(engine.size() + 2);

    for (const std::uint8_t id : engine) {
        stream.push_back(command(id, stream.size()));
    }

    stream.push_back(command(30, stream.size()));
    stream.push_back(command(2, stream.size()));
    StepFeed feed(stream, true);
    auto state = match(false);
    const std::vector<std::uint8_t> handed{9, 10, 13, 99, 102, 107, 109, 110, 111, 112, 116, 2};
    CHECK(next_step(feed, *state, 1, false) == handed);
    CHECK(next_step(feed, *state, 2, false) == std::vector<std::uint8_t>{2});
}

TEST_CASE("with the round over a sync point still to come keeps the engine's own frames going", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(8, 0, 3), command(30, 8)};
    StepFeed feed(stream, true);
    auto state = match(false);
    state->objects.get<wh::sim::Manager>(state->objects.root()).turn.round_over = 1;
    CHECK(next_step(feed, *state, 1, false) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 3, false) == std::vector<std::uint8_t>{8, 2});
    // The 30 is a turn's: with the round over, playback ends.
    CHECK_FALSE(feed.next(*state).has_value());
}

TEST_CASE("a turn that ends a frame before its sync point hands the 8 over after that frame", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(30, 0), command(2, 4), command(0, 5), command(8, 6, 2)};
    StepFeed feed(stream, true);
    auto state = match(true);
    CHECK(next_step(feed, *state, 0, true) == std::vector<std::uint8_t>{30, 2});
    CHECK(next_step(feed, *state, 1, true) == std::vector<std::uint8_t>{2});
    CHECK(next_step(feed, *state, 2, false) == std::vector<std::uint8_t>{8, 0, 2});
}

TEST_CASE("a turn that ends on its sync point's frame hands the 8 over with that frame", "[step-feed]") {
    const std::vector<RecordedCommand> stream{command(30, 0), command(2, 4), command(0, 5), command(8, 6, 1)};
    StepFeed feed(stream, true);
    auto state = match(true);
    CHECK(next_step(feed, *state, 0, true) == std::vector<std::uint8_t>{30, 2});
    CHECK(next_step(feed, *state, 1, true) == std::vector<std::uint8_t>{8, 2});
    CHECK(next_step(feed, *state, 2, false) == std::vector<std::uint8_t>{0, 2});
}

TEST_CASE("a turn's end measures the next command's frame with a 32-bit sub that wraps", "[step-feed]") {
    // INT32_MIN less frame 1 wraps to INT32_MAX: a frame ahead, so the engine
    // frames before the 0, and the 8 is too far ahead to go with it.
    const std::vector<RecordedCommand> stream{command(30, 0), command(2, 4), command(0, 5),
                                              command(8, 6, std::numeric_limits<std::int32_t>::min())};
    StepFeed feed(stream, true);
    auto state = match(true);
    CHECK(next_step(feed, *state, 0, true) == std::vector<std::uint8_t>{30, 2});
    CHECK(next_step(feed, *state, 1, true) == std::vector<std::uint8_t>{2});
    // Between turns the 8's frame, compared signed, has come.
    CHECK(next_step(feed, *state, 2, false) == std::vector<std::uint8_t>{0, 8, 2});
    CHECK(feed.played_through());
    CHECK_FALSE(feed.next(*state).has_value());
}
