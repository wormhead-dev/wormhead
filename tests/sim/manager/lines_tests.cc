// SPDX-License-Identifier: GPL-3.0-or-later
// The message board at the top of the screen: its ring of lines, the fade
// and hold of the line shown, and the speech that fills it.
#include <manager/lines.hh>
#include <manager/reaction_marks.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/line_queued.hh>
#include <wh/sim/messages/status_line.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <utility>

using namespace wh::sim;
using wh::sim::testing::TestMatch;

namespace {

// Ticks the board until its state changes; how many ticks that took.
int ticks_in_state(Manager& manager, MatchState& state) {
    const LineState before = state.transient.lines.state;
    int ticks = 0;
    while (state.transient.lines.state == before && ticks < 1000) {
        tick_lines(manager, state);
        ++ticks;
    }

    return ticks;
}

// How many frames the board holds its line when `lines` wait, the first
// of them of `kind`: the line is faded in first.
int hold_ticks(int lines, std::int32_t kind) {
    MatchState state{};
    Manager manager{};
    post_line(state, kind, false);

    for (int line = 1; line < lines; ++line) {
        post_line(state, 1, false);
    }

    ticks_in_state(manager, state);
    ticks_in_state(manager, state);
    return ticks_in_state(manager, state);
}

// Runs f(delivery) as the manager would.
template <typename F>
void as_manager(TestMatch& match, const F& f) {
    match.call(match.root, [&](auto&, MatchDelivery& delivery) { f(delivery); });
}

}  // namespace

TEST_CASE("a line joins the board after the last, a negative kind marked to be held long", "[board]") {
    MatchState state{};
    const LineQueue& board = state.transient.lines;
    CHECK(no_lines_queued(state));
    post_line(state, 5, false);
    CHECK(board.head == 1u);
    CHECK(board.tail == 0u);
    CHECK(board.long_hold[0] == 0u);
    CHECK_FALSE(no_lines_queued(state));
    post_line(state, -1, false);
    CHECK(board.head == 2u);
    CHECK(board.long_hold[1] == 1u);
}

TEST_CASE("a full board drops the next line", "[board]") {
    MatchState state{};
    const LineQueue& board = state.transient.lines;

    // The ring has 20 places, one always free: it holds 19 lines.
    for (int line = 0; line < 19; ++line) {
        post_line(state, 1, false);
    }

    CHECK(board.head == 19u);
    post_line(state, -1, false);
    CHECK(board.head == 19u);
    CHECK(board.long_hold[19] == 0u);

    // The same where the ring wraps: the line before the one shown is the
    // last free place.
    MatchState wrapped{};
    wrapped.transient.lines.tail = 5;
    wrapped.transient.lines.head = 4;
    post_line(wrapped, -1, false);
    CHECK(wrapped.transient.lines.head == 4u);
    CHECK(wrapped.transient.lines.long_hold[4] == 0u);
}

TEST_CASE("a line said with clear empties the board before it joins", "[board]") {
    MatchState state{};
    LineQueue& board = state.transient.lines;
    board.tail = 3;
    board.head = 7;
    board.state = LineState::HOLDING;
    post_line(state, -2, true);
    CHECK(board.tail == 3u);
    CHECK(board.head == 4u);
    CHECK(board.state == LineState::NONE);
    CHECK(board.long_hold[3] == 1u);
}

TEST_CASE("the line shown fades in over four frames, is held a second and fades out over four", "[board]") {
    MatchState state{};
    Manager manager{};
    const LineQueue& board = state.transient.lines;
    post_line(state, 1, false);
    tick_lines(manager, state);
    CHECK(board.state == LineState::FADING_IN);
    CHECK(board.fade == 0);
    // 0x4CCC a frame: four frames pass 1.0.
    CHECK(ticks_in_state(manager, state) == 4);
    CHECK(board.state == LineState::HOLDING);
    CHECK(board.fade == 0x10000);
    CHECK(board.hold_ms == 0u);
    // Held while the count, 20 ms a frame, is 1000 or less.
    CHECK(ticks_in_state(manager, state) == 51);
    CHECK(board.state == LineState::FADING_OUT);
    CHECK(board.hold_ms == 1020u);
    CHECK(ticks_in_state(manager, state) == 4);
    CHECK(board.state == LineState::NONE);
    CHECK(board.tail == 1u);
    CHECK(no_lines_queued(state));
    // An empty board stays as it is.
    const LineQueue before = board;
    tick_lines(manager, state);
    CHECK(board == before);
    CHECK(manager.frame.board_long_hold == 0u);
}

TEST_CASE("the more lines wait, the shorter each is held", "[board]") {
    // 1000 ms for one line, 875 for two, 750 for three or more.
    CHECK(hold_ticks(1, 1) == 51);
    CHECK(hold_ticks(2, 1) == 44);
    CHECK(hold_ticks(3, 1) == 38);
    CHECK(hold_ticks(5, 1) == 38);
}

TEST_CASE("a line of a negative kind is held three times as long", "[board]") {
    CHECK(hold_ticks(1, -1) == 151);
    CHECK(hold_ticks(2, -1) == 132);
}

TEST_CASE("the ring's lines wait from the line shown round to the last written", "[board]") {
    MatchState state{};
    Manager manager{};
    LineQueue& board = state.transient.lines;
    // Lines 18, 19 and 0 wait: three lines, 750 ms.
    board.tail = 18;
    board.head = 1;
    board.state = LineState::HOLDING;
    board.fade = 0x10000;
    CHECK(ticks_in_state(manager, state) == 38);
}

TEST_CASE("the manager learns whether the line shown is held long, except while it is held", "[board]") {
    MatchState state{};
    Manager manager{};
    const LineQueue& board = state.transient.lines;
    post_line(state, -3, false);
    tick_lines(manager, state);
    CHECK(manager.frame.board_long_hold == 1u);
    ticks_in_state(manager, state);
    CHECK(board.state == LineState::HOLDING);
    // The holding frames return before the flag is written.
    manager.frame.board_long_hold = 7;
    tick_lines(manager, state);
    CHECK(manager.frame.board_long_hold == 7u);
    ticks_in_state(manager, state);
    CHECK(board.state == LineState::FADING_OUT);
    CHECK(manager.frame.board_long_hold == 1u);
    ticks_in_state(manager, state);
    CHECK(board.state == LineState::NONE);
    CHECK(manager.frame.board_long_hold == 0u);
}

TEST_CASE("a board in a state it does not know keeps it", "[board]") {
    MatchState state{};
    Manager manager{};
    LineQueue& board = state.transient.lines;
    post_line(state, -1, false);
    board.state = static_cast<LineState>(7);  // no state of WA.exe's
    board.fade = 0x1234;
    tick_lines(manager, state);
    CHECK(board.state == static_cast<LineState>(7));
    CHECK(board.fade == 0x1234);
    CHECK(manager.frame.board_long_hold == 1u);
}

TEST_CASE("a line said reaches the board through the manager's message STATUS_LINE", "[board]") {
    TestMatch match({1});
    const LineQueue& board = match.state.transient.lines;
    as_manager(match, [](MatchDelivery& delivery) { say(delivery, -4, 0); });
    CHECK(board.head == 1u);
    CHECK(board.long_hold[0] == 1u);
    // With the clear flag the board is emptied first.
    as_manager(match, [](MatchDelivery& delivery) { say(delivery, 9, 1); });
    CHECK(board.tail == 0u);
    CHECK(board.head == 1u);
    CHECK(board.long_hold[0] == 0u);
}

TEST_CASE("a random line draws from the match's generator, then is said", "[board]") {
    TestMatch match({1});
    match.state.data.random.match_random = 77;
    match.state.data.frame.frame = 5;
    wh::math::MatchRandom expected(77);
    expected.next(5);
    as_manager(match, [](MatchDelivery& delivery) { say_random_line(delivery, -MATCH_LINE, FLASH_LIST); });
    CHECK(match.state.data.random.match_random == expected.state());
    CHECK(match.state.transient.lines.head == 1u);
    CHECK(match.state.transient.lines.long_hold[0] == 1u);
    // The line's words: the list, and the draw's low byte that picks from it.
    const auto lines = match.events.told<LineQueued>();
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].text == LineText{.kind = LineTextKind::LIST, .id = FLASH_LIST, .draw = expected.state() & 0xFF});
}

TEST_CASE("WA.exe's own empty line draws too, and has no words", "[board]") {
    TestMatch match({1});
    as_manager(match, [](MatchDelivery& delivery) { say_random_line(delivery, MATCH_LINE, 0); });
    CHECK(match.state.data.random.match_random != 0u);
    const auto lines = match.events.told<LineQueued>();
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].text == LineText{});
}

TEST_CASE("a count left is none, one, or the number, plural when the plural lines are on", "[board]") {
    CHECK(count_left_text(0, true) == LineText{.kind = LineTextKind::STRING, .id = NONE_LEFT_STRING});
    CHECK(count_left_text(1, true) == LineText{.kind = LineTextKind::STRING, .id = ONE_LEFT_STRING});
    CHECK(count_left_text(-2, true) == LineText{.kind = LineTextKind::STRING, .id = ONE_LEFT_STRING});
    CHECK(count_left_text(3, false) == LineText{.kind = LineTextKind::STRING, .id = SOME_LEFT_STRING, .number = 3});
    CHECK(count_left_text(3, true) ==
          LineText{
              .kind = LineTextKind::STRING, .id = SOME_LEFT_STRING, .number = 3, .number_style = NumberStyle::PLURAL});
}

TEST_CASE("a reaction with a positive trigger empties the board first", "[board]") {
    // Two lines wait from slot 3.
    for (const auto& [trigger, head] : {std::pair{1, 4u}, std::pair{0, 6u}, std::pair{-2, 6u}}) {
        TestMatch match({1});
        LineQueue& board = match.state.transient.lines;
        board.head = 5;
        board.tail = 3;
        as_manager(match, [&](MatchDelivery& delivery) { say_reaction(delivery, trigger, 20, {}, VICTORY_LIST); });
        CHECK(board.head == head);
    }
}

TEST_CASE("a reaction draws and is said; a team named with '!' clears the board by its mark", "[board]") {
    const std::array<std::uint8_t, 4> marked{'!', 'B', 'o', 'b'};
    const std::array<std::uint8_t, 3> plain{'B', 'o', 'b'};

    struct Case {
        std::int32_t trigger = 0;
        std::uint8_t plain_team_names = 0;
        std::span<const std::uint8_t> name;
        bool marked = false;
    };

    // Only a reaction with a negative trigger, under the older rule, in the
    // voice of a name starting with '!'.
    for (const Case& test : {Case{1, 0, marked, false}, Case{-1, 1, marked, false}, Case{-1, 0, {}, false},
                             Case{-1, 0, plain, false}, Case{-1, 0, marked, true}, Case{-4, 0, marked, true}}) {
        CAPTURE(test.trigger, test.plain_team_names, test.marked);
        TestMatch match({1});
        match.state.setup.plain_team_names = test.plain_team_names;
        match.state.setup.message_set = 3;
        LineQueue& board = match.state.transient.lines;
        board.head = 5;
        board.tail = 3;
        wh::math::MatchRandom expected(0);
        expected.next(0);
        const std::uint32_t draw = expected.state() & 0xFF;
        as_manager(match, [&](MatchDelivery& delivery) {
            say_reaction(delivery, test.trigger, 20, test.name, DEATH_LIST, 7);
        });
        CHECK(match.state.data.random.match_random == expected.state());
        bool clears = test.trigger >= 0;

        if (test.marked) {
            const std::int32_t reaction = ~test.trigger;
            const ReactionMarks marks =
                reaction_marks(3, match.state.settings.rules(), false, static_cast<std::size_t>(reaction));
            clears = marks.marks.at(draw % marks.count) != 0;
        }

        CHECK(board.head == (clears ? 4u : 6u));
        const auto lines = match.events.told<LineQueued>();
        REQUIRE(lines.size() == 1);
        CHECK(
            lines[0].text ==
            LineText{
                .kind = LineTextKind::LIST, .id = DEATH_LIST, .draw = draw, .number = 7, .name = line_name(test.name)});
    }
}