// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::RoundEnd: the engine fades to black by 1310 an engine frame
// once the round is over, and stops when the fade is whole; the menu's quit
// and draw and a peer's end of the match end it too.
#include <wh/match_engine/round_end.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

using wh::match_engine::EnginePhase;
using wh::match_engine::RoundEnd;

namespace {

wh::sim::Command end_of_match(std::vector<std::int32_t> payload) {
    return {.id = wh::sim::MessageId::MATCH_END, .payload = std::move(payload), .size = 8};
}

// An engine frame's end: the round-over check, then the fade's frame. False
// once the engine has stopped.
bool engine_frame(RoundEnd& end, const wh::sim::MatchState& match) {
    static_cast<void>(end.check_round_over(match));
    return end.fade_frame();
}

// Fades a whole round's end out: 51 frames, then the engine stops.
void fade_out(RoundEnd& end, const wh::sim::MatchState& match) {
    for (int frame = 1; frame <= 51; ++frame) {
        CHECK(engine_frame(end, match));
    }

    CHECK(end.fade() == 51 * 1310);
    CHECK_FALSE(engine_frame(end, match));
    CHECK(end.stopped());
}

}  // namespace

TEST_CASE("the engine goes on while the round is not over, or there is no manager", "[round-end]") {
    RoundEnd end;
    wh::sim::MatchState match;
    CHECK_FALSE(end.check_round_over(match));
    CHECK(end.fade_frame());
    static_cast<void>(match.objects.add_root(wh::sim::Team{}));
    CHECK(engine_frame(end, match));
    wh::sim::MatchState managed;
    static_cast<void>(managed.objects.add_root(wh::sim::Manager{}));
    CHECK(engine_frame(end, managed));
    CHECK(end.fade() == 0);
    CHECK(end.state() == wh::sim::EndState::PLAYING);
}

TEST_CASE("the round's end fades 51 engine frames to black, then the engine stops", "[round-end]") {
    RoundEnd end;
    wh::sim::MatchState match;
    const wh::sim::ObjectId root = match.objects.add_root(wh::sim::Manager{});
    match.objects.get<wh::sim::Manager>(root).turn.round_over = 1;
    CHECK_FALSE(end.ending());
    // The frame that sees the round over fades too, and the manager is told,
    // that frame only.
    CHECK(end.check_round_over(match));
    CHECK(end.state() == wh::sim::EndState::ROUND_OVER);
    CHECK(end.fade_frame());
    CHECK(end.ending());
    CHECK(end.fade() == 1310);
    CHECK_FALSE(end.check_round_over(match));
    // Even with the round taken back, the end goes on.
    match.objects.get<wh::sim::Manager>(root).turn.round_over = 0;

    for (int frame = 2; frame <= 51; ++frame) {
        CHECK(end.fade_frame());
    }

    CHECK(end.fade() == 51 * 1310);
    CHECK_FALSE(end.fade_frame());
    CHECK(end.fade() == 51 * 1310);
    CHECK_FALSE(engine_frame(end, match));
    // Once ending, a peer's end of the match changes nothing.
    end.heard(std::vector{end_of_match({0, 1})});
    CHECK_FALSE(engine_frame(end, match));
    CHECK(end.state() == wh::sim::EndState::ROUND_OVER);
}

TEST_CASE("the engine's phase holds the game's values", "[round-end]") {
    CHECK(std::to_underlying(EnginePhase::PLAYING) == 0);
    CHECK(std::to_underlying(EnginePhase::WAITING) == 2);
    CHECK(std::to_underlying(EnginePhase::LEAVING) == 3);
    CHECK(std::to_underlying(EnginePhase::FADING) == 4);
    CHECK(std::to_underlying(EnginePhase::STOPPED) == 5);

    wh::sim::MatchState match;
    const wh::sim::ObjectId root = match.objects.add_root(wh::sim::Manager{});
    match.objects.get<wh::sim::Manager>(root).turn.round_over = 1;

    // Over a network: the peers waited for, then the fade.
    RoundEnd online;
    CHECK(online.phase() == EnginePhase::PLAYING);
    CHECK(online.check_round_over_online(match));
    CHECK(online.phase() == EnginePhase::WAITING);
    CHECK(online.waiting());
    CHECK_FALSE(online.ending());
    online.end_wait();
    CHECK(online.phase() == EnginePhase::FADING);
    CHECK_FALSE(online.waiting());

    // This machine's quit over a network: what it sends goes first.
    RoundEnd leaving;
    leaving.quit_online();
    CHECK(leaving.phase() == EnginePhase::LEAVING);
    CHECK(leaving.leaving());
    CHECK(leaving.state() == wh::sim::EndState::QUIT);
    leaving.end_wait();
    CHECK(leaving.phase() == EnginePhase::FADING);

    // Stopped, the engine stays stopped.
    fade_out(leaving, match);
    CHECK(leaving.phase() == EnginePhase::STOPPED);
    CHECK(leaving.ending());
    leaving.draw();
    CHECK(leaving.phase() == EnginePhase::STOPPED);
}

TEST_CASE("a stopped engine does not see the round over", "[round-end]") {
    RoundEnd end;
    wh::sim::MatchState match;
    const wh::sim::ObjectId root = match.objects.add_root(wh::sim::Manager{});
    end.heard(std::vector{end_of_match({0, 1})});
    fade_out(end, match);
    match.objects.get<wh::sim::Manager>(root).turn.round_over = 1;
    CHECK_FALSE(end.check_round_over(match));
    CHECK(end.state() == wh::sim::EndState::PLAYING);
    // Nor a peer's end of the match.
    end.heard(std::vector{end_of_match({1, 0})});
    CHECK(end.state() == wh::sim::EndState::PLAYING);
    CHECK(end.stopped());
}

TEST_CASE("a peer's end of the match of kind 0 to 2, or with no second word, ends the round", "[round-end]") {
    const wh::sim::MatchState match;

    for (const std::vector<std::int32_t>& payload :
         {std::vector<std::int32_t>{0, 1}, {1, 1}, {2, 1}, {3, 0}, {9, 0}, {-1, 0}, {}}) {
        CAPTURE(payload);
        RoundEnd end;
        // Other commands pass by.
        end.heard(std::vector{wh::sim::Command{.id = wh::sim::MessageId::FRAME}});
        CHECK_FALSE(end.ending());
        end.heard(std::vector{end_of_match(payload)});
        CHECK(end.ending());
        CHECK(std::to_underlying(end.state()) == (payload.empty() ? 0 : payload.front()));
        CHECK(end.fade() == 0);
        fade_out(end, match);
    }
}

TEST_CASE("a peer's end of the match of kind 3 to 9 with its second word answers the engine alone", "[round-end]") {
    const wh::sim::MatchState match;

    for (const std::int32_t kind : {3, 4, 9, 10, -1}) {
        CAPTURE(kind);
        RoundEnd end;
        end.heard(std::vector{end_of_match({kind, 1})});
        CHECK_FALSE(end.ending());
        CHECK(engine_frame(end, match));
        CHECK(end.fade() == 0);
    }
}

TEST_CASE("after a peer's end of kind 0 the round's own end fades again from black's start", "[round-end]") {
    RoundEnd end;
    wh::sim::MatchState match;
    const wh::sim::ObjectId root = match.objects.add_root(wh::sim::Manager{});
    end.heard(std::vector{end_of_match({0, 1})});
    CHECK(engine_frame(end, match));
    // Already fading: a second one changes nothing.
    end.heard(std::vector{end_of_match({0, 1})});
    CHECK(engine_frame(end, match));
    CHECK(end.fade() == 2 * 1310);
    // The end state is still 0: the round over starts the fade over.
    match.objects.get<wh::sim::Manager>(root).turn.round_over = 1;
    CHECK(end.check_round_over(match));
    CHECK(end.fade_frame());
    CHECK(end.fade() == 1310);
    // Then it is 3, and neither starts it over again.
    end.heard(std::vector{end_of_match({0, 1})});
    CHECK(engine_frame(end, match));
    CHECK(end.fade() == 2 * 1310);
}

TEST_CASE("after a peer's end of kind 1 the round's own end leaves the fade be", "[round-end]") {
    RoundEnd end;
    wh::sim::MatchState match;
    const wh::sim::ObjectId root = match.objects.add_root(wh::sim::Manager{});
    CHECK(end.engine_steps());
    end.heard(std::vector{end_of_match({1, 1})});
    // The end state at 1: the engine takes no steps.
    CHECK_FALSE(end.engine_steps());
    CHECK(engine_frame(end, match));
    match.objects.get<wh::sim::Manager>(root).turn.round_over = 1;
    CHECK(engine_frame(end, match));
    CHECK(end.fade() == 2 * 1310);
}

TEST_CASE("the menu's quit and draw end the round, and the engine takes no more steps", "[round-end]") {
    RoundEnd quit;
    quit.quit();
    CHECK(quit.state() == wh::sim::EndState::QUIT);
    CHECK(quit.ending());
    CHECK_FALSE(quit.engine_steps());
    RoundEnd draw;
    draw.draw();
    CHECK(draw.state() == wh::sim::EndState::DRAW);
    CHECK(draw.ending());
    CHECK_FALSE(draw.engine_steps());
    const wh::sim::MatchState match;
    fade_out(draw, match);
}
