// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's message board lines: each line's text, font and
// team, kept as the match tells them, and the board's drawing read from them.
#include <wh/renderer/match_view/hud/board_lines.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>

using wh::renderer::match_view::BoardLineError;
using wh::renderer::match_view::BoardLines;
using wh::renderer::match_view::HudLook;

namespace {

namespace sim = wh::sim;

sim::LineQueued joined(std::uint32_t slot, std::int32_t kind, std::int32_t team = 0, std::int32_t team_only = 0) {
    return {.line = {.team = team, .team_only = team_only, .clear = 0, .text_key = 0, .kind = kind}, .slot = slot};
}

HudLook look() {
    HudLook look{.view_height = 400};
    look.palette[7] = 70;
    look.palette[8] = 80;
    return look;
}

}  // namespace

TEST_CASE("a line's font comes from its kind's magnitude", "[board-lines]") {
    CHECK(wh::renderer::match_view::board_line_slot(0) == 10);
    CHECK(wh::renderer::match_view::board_line_slot(1) == 0);
    CHECK(wh::renderer::match_view::board_line_slot(17) == 0);
    CHECK(wh::renderer::match_view::board_line_slot(23) == 6);
    CHECK(wh::renderer::match_view::board_line_slot(-23) == 6);
    CHECK(wh::renderer::match_view::board_line_slot(24) == 9);
    CHECK(wh::renderer::match_view::board_line_slot(28) == 6);
    CHECK(wh::renderer::match_view::board_line_slot(29).error() == BoardLineError::KIND_OUTSIDE);
    CHECK(wh::renderer::match_view::board_line_slot(std::numeric_limits<std::int32_t>::min()).error() ==
          BoardLineError::KIND_OUTSIDE);
}

TEST_CASE("a joined line keeps its team, its font and 127 characters of its text", "[board-lines]") {
    BoardLines lines{};
    REQUIRE(wh::renderer::match_view::join_board_line(lines, joined(3, -19, 2, 1), "Boggy B takes a dive"));
    CHECK(lines[3].team == 2);
    CHECK(lines[3].long_hold);
    CHECK(lines[3].team_only);
    CHECK(lines[3].slot == 2);
    CHECK(lines[3].text == "Boggy B takes a dive");
    const std::string long_text(200, 'x');
    REQUIRE(wh::renderer::match_view::join_board_line(lines, joined(19, 23), long_text));
    CHECK(lines[19].text.size() == 127);
    CHECK_FALSE(lines[19].long_hold);
    CHECK_FALSE(lines[19].team_only);
}

TEST_CASE("a line past the board or of a kind past the table is refused", "[board-lines]") {
    BoardLines lines{};
    CHECK(wh::renderer::match_view::join_board_line(lines, joined(20, 1), "a").error() == BoardLineError::SLOT_OUTSIDE);
    CHECK(wh::renderer::match_view::join_board_line(lines, joined(0, 40), "a").error() == BoardLineError::KIND_OUTSIDE);
    CHECK(lines[0].text.empty());
}

TEST_CASE("the board shows the line at its tail, seen where its team is", "[board-lines]") {
    const auto match = std::make_unique<sim::MatchState>();
    BoardLines lines{};
    REQUIRE(wh::renderer::match_view::join_board_line(lines, joined(5, 18, 3, 1), "Red's turn"));
    const wh::renderer::match_view::HudSlides slides{.replay = 0x4000};
    std::array<bool, wh::renderer::match_view::BOARD_TEAM_SLOTS> seen{};

    // Nothing shows while the board is empty.
    auto scene = wh::renderer::match_view::board_scene(*match, lines, look(), slides, seen);
    CHECK_FALSE(scene.showing);
    CHECK(scene.text.empty());
    CHECK(scene.background == 80);
    CHECK(scene.border == 70);
    CHECK(scene.screen_height == 400);
    CHECK(scene.replay_slide == 0x4000);

    match->transient.lines.state = wh::sim::LineState::HOLDING;
    match->transient.lines.tail = 25;  // modulo 20: line 5
    match->transient.lines.fade = 0x8000;
    scene = wh::renderer::match_view::board_scene(*match, lines, look(), slides, seen);
    CHECK(scene.showing);
    CHECK(scene.text == "Red's turn");
    CHECK(scene.slot == 1);
    CHECK(scene.team_only);
    CHECK_FALSE(scene.team_shown);
    CHECK(scene.fade == 0x8000);
    seen[3] = true;
    CHECK(wh::renderer::match_view::board_scene(*match, lines, look(), slides, seen).team_shown);

    // A team past the board's seven is never seen.
    lines[5].team = 7;
    CHECK_FALSE(wh::renderer::match_view::board_scene(*match, lines, look(), slides, seen).team_shown);
    lines[5].team = -1;
    CHECK_FALSE(wh::renderer::match_view::board_scene(*match, lines, look(), slides, seen).team_shown);
}
