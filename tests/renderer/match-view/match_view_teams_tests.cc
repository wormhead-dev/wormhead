// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::MatchView's teams: each team object's message RENDER
// (its utilities' strip, its cursor and its ready prompt) as the step's cursor
// events, message PRESENTATION and message DISPLAY_FRAME leave the team's look.
#include <wh/renderer/match_view/match_view.hh>

#include <support/match_view_fakes.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ScreenImage;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::MatchView;

namespace {

namespace sim = wh::sim;
namespace fakes = wh::renderer::match_view::testing;

constexpr std::int32_t COLOUR = 2;
constexpr std::uint32_t CURSOR_SPRITE = 32 + COLOUR;
constexpr std::uint32_t MARK_SPRITE = 38 + COLOUR;

struct Fixture {
    fakes::MatchFixture base;
    sim::ObjectId team_id{};
    std::vector<std::uint8_t> icon_pixels = std::vector<std::uint8_t>(std::size_t{32} * 32, 5);

    Fixture() {
        sim::MatchState& match = *base.match;
        sim::Team team{};
        team.block.team = 1;
        team.block.player = 0;  // this machine's (the settings' local_player is 0)
        team.block.has_turn = 1;
        team.block.speech_bank = COLOUR;
        team.block.ready_countdown_ms = 3000;
        team_id = match.objects.add(match.objects.root(), team);
        match.data.teams.teams[0].flags = 0x04;  // the laser sight
        base.settings->team_count = 1;
        base.settings->roster[0].player = 0;
        base.settings->roster[0].name = {'R', 'e', 'd'};
    }

    [[nodiscard]] MatchView view() const {
        return MatchView({.settings = *base.settings, .panel_wanted = true, .ready_label = "Ready"});
    }

    sim::Team& team() { return std::get<sim::Team>(base.match->objects.at(team_id).kind); }
};

struct Drawn {
    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    wh::renderer::match_view::FrameRefusals refusals;

    [[nodiscard]] std::size_t sprites(std::uint32_t sprite) const {
        return static_cast<std::size_t>(std::ranges::count_if(list.records(), [&](const auto& record) {
            const auto* drawn = std::get_if<WorldSprite>(&record);
            return drawn != nullptr && drawn->sprite == sprite;
        }));
    }

    [[nodiscard]] bool strip_shown() const {
        return std::ranges::any_of(list.records(), [](const auto& record) {
            const auto* drawn = std::get_if<ScreenImage>(&record);
            return drawn != nullptr && drawn->image == wh::renderer::ImageId{fakes::TEAM_STRIP_ID};
        });
    }
};

void frame(Drawn& drawn, MatchView& view, Fixture& fixture, const wh::renderer::match_view::FrameInput& input,
           const wh::renderer::ImageView& icon) {
    drawn.pictures.match.strip_icons.at(2) = icon;
    view.slide(*fixture.base.match, {.speed = 0x10000});
    drawn.refusals = view.frame(*fixture.base.match, input, drawn.pictures.match, drawn.list);
}

wh::renderer::ImageView icon_of(const Fixture& fixture) {
    return {.width = 32, .height = 32, .stride = 32, .pixels = fixture.icon_pixels};
}

}  // namespace

TEST_CASE("a team draws its strip, its cursor and its ready prompt", "[match-view][teams]") {
    Fixture fixture;
    MatchView view = fixture.view();
    // The cursor goes up for this machine's player.
    view.on_event(sim::CursorTaken{.team = 1}, fixture.base.texts);
    view.after_step(*fixture.base.match);
    wh::renderer::match_view::FrameInput input = fakes::input();
    input.cursor = {.x = Fixed::from_int(100), .y = Fixed::from_int(50), .faded = false};
    input.camera.x = Fixed::from_int(200);
    Drawn drawn;
    frame(drawn, view, fixture, input, icon_of(fixture));
    CHECK_FALSE(drawn.refusals.team_strip.has_value());
    CHECK_FALSE(drawn.refusals.ready_prompt.has_value());
    CHECK(drawn.strip_shown());  // in place at a speed of 1.0
    CHECK(drawn.sprites(CURSOR_SPRITE) == 1);
    CHECK(view.lean() == 200);  // the cursor left of the view's centre
    REQUIRE(drawn.pictures.teams.texts.size() == 1);
    CHECK(drawn.pictures.teams.texts.front() == "Red : 3 Ready");
    // Down again: no cursor; the mark still shows.
    fixture.team().unhashed.marked = 1;
    view.on_event(sim::CursorReleased{.team = 1}, fixture.base.texts);
    view.after_step(*fixture.base.match);
    Drawn released;
    frame(released, view, fixture, input, icon_of(fixture));
    CHECK(released.sprites(CURSOR_SPRITE) == 0);
    CHECK(released.sprites(MARK_SPRITE) == 1);
    CHECK(view.lean() == 0);
}

TEST_CASE("the step's cursor events reach their teams; message PRESENTATION turns the arrow", "[match-view][teams]") {
    Fixture fixture;
    MatchView view = fixture.view();
    // Another machine's team placing at a point, put near the right edge.
    fixture.team().block.player = 3;
    fixture.base.match->setup.map_right = Fixed::from_int(100);
    view.on_event(sim::CursorTaken{.team = 1}, fixture.base.texts);
    view.on_event(sim::CursorPlaced{.team = 1, .x = Fixed::from_int(99).raw(), .from_aim = true}, fixture.base.texts);
    // Events for a team with no object, or past the teams, change nothing.
    view.on_event(sim::CursorReleased{.team = 3}, fixture.base.texts);
    view.on_event(sim::CursorReleased{.team = 0}, fixture.base.texts);
    view.after_step(*fixture.base.match);
    const auto angle_drawn = [&] {
        Drawn drawn;
        frame(drawn, view, fixture, fakes::input(), icon_of(fixture));

        for (const auto& record : drawn.list.records()) {
            if (const auto* sprite = std::get_if<WorldSprite>(&record);
                sprite != nullptr && sprite->sprite == CURSOR_SPRITE) {
                return sprite->phase;
            }
        }

        return -1;
    };
    CHECK(angle_drawn() == 0);
    view.presentation(*fixture.base.match);
    CHECK(angle_drawn() == (0x6800 * 0x3333) >> 16);
    // Message SET_CURSOR_WAY turns it the other way.
    view.on_event(sim::CursorTurned{.team = 1, .way = -1}, fixture.base.texts);
    view.after_step(*fixture.base.match);
    view.presentation(*fixture.base.match);
    const std::int32_t turned = angle_drawn();
    CHECK(turned < (0x6800 * 0x3333) >> 16);
    // Message POINTER_MOVED's move between steps turns it back toward the edge's way;
    // a team the match has not is left.
    view.cursor_moved(*fixture.base.match, 3, Fixed::from_int(99).raw());
    view.cursor_moved(*fixture.base.match, 0, Fixed::from_int(99).raw());
    view.presentation(*fixture.base.match);
    const std::int32_t eased = angle_drawn();
    CHECK(eased < turned);
    view.cursor_moved(*fixture.base.match, 1, Fixed::from_int(99).raw());
    view.presentation(*fixture.base.match);
    CHECK(angle_drawn() > eased);
}

TEST_CASE("a reload takes a team's cursor down and its strip out of sight", "[match-view][teams]") {
    Fixture fixture;
    MatchView view = fixture.view();
    view.on_event(sim::CursorTaken{.team = 1}, fixture.base.texts);
    view.after_step(*fixture.base.match);
    wh::renderer::match_view::FrameInput input = fakes::input();
    input.cursor = {.x = Fixed::from_int(100), .y = Fixed::from_int(50), .faded = false};
    Drawn before;
    frame(before, view, fixture, input, icon_of(fixture));
    REQUIRE(before.strip_shown());
    REQUIRE(before.sprites(CURSOR_SPRITE) == 1);
    view.reloaded();
    // Drawn as it stands, before a frame's slide brings the strip in again.
    Drawn after;
    after.pictures.match.strip_icons.at(2) = icon_of(fixture);
    after.refusals = view.frame(*fixture.base.match, input, after.pictures.match, after.list);
    CHECK_FALSE(after.strip_shown());
    CHECK(after.sprites(CURSOR_SPRITE) == 0);
}

TEST_CASE("the drain's camera is the frame's, shaken across", "[match-view]") {
    Fixture fixture;
    MatchView view = fixture.view();
    auto& manager = std::get<sim::Manager>(fixture.base.match->objects.at(fixture.base.match->objects.root()).kind);
    manager.frame.quake_target = Fixed::from_raw(0x4000);
    manager.frame.quake = Fixed::from_raw(0x2000);
    view.after_step(*fixture.base.match);
    CHECK(view.shake().amount() == 0x10000);
    wh::renderer::match_view::FrameInput input = fakes::input();
    input.camera.x = Fixed::from_int(100);
    input.drawn_part = 37450;  // with three frames shown, a half turn
    input.look.frames_shown = 3;
    CHECK(view.drain_camera(input).x == Fixed::from_int(99));
    CHECK(view.drain_camera(input).y == input.camera.y);
}

TEST_CASE("a team past the teams, an unshown strip and refusals", "[match-view][teams]") {
    Fixture fixture;
    // A second team's object numbered past the teams draws nothing and
    // keeps no look.
    sim::Team stray{};
    stray.block.team = 9;
    static_cast<void>(fixture.base.match->objects.add(fixture.base.match->objects.root(), stray));
    // A kind with no drawing of its own is passed over.
    static_cast<void>(fixture.base.match->objects.add(fixture.base.match->objects.root(), sim::EventListener{}));
    MatchView view = fixture.view();
    view.on_event(sim::CursorTaken{.team = 9}, fixture.base.texts);
    view.after_step(*fixture.base.match);
    view.presentation(*fixture.base.match);
    Drawn plain;
    frame(plain, view, fixture, fakes::input(), icon_of(fixture));
    CHECK(plain.strip_shown());
    CHECK(plain.pictures.teams.texts.size() == 1);
    // A short icon refuses the strip; a failing text the prompt, once each
    // for two teams.
    sim::Team second{};
    second.block.team = 2;
    second.block.has_turn = 1;
    second.block.ready_countdown_ms = 1000;
    static_cast<void>(fixture.base.match->objects.add(fixture.base.match->objects.root(), second));
    fixture.base.match->data.teams.teams[1].flags = 0x04;
    fixture.base.settings->team_count = 2;
    fixture.base.settings->roster[1].player = 0;
    MatchView both = fixture.view();
    const std::array<std::uint8_t, 1> short_pixels{1};
    Drawn refused;
    refused.pictures.teams.fail = true;
    frame(refused, both, fixture, fakes::input(), {.width = 32, .height = 32, .stride = 32, .pixels = short_pixels});
    CHECK(refused.refusals.team_strip.has_value());
    CHECK(refused.refusals.ready_prompt.has_value());
    // Out of its turn the strip slides away.
    fixture.team().block.has_turn = 0;
    Drawn hidden;
    wh::renderer::match_view::FrameInput input = fakes::input();
    frame(hidden, view, fixture, input, icon_of(fixture));
    CHECK_FALSE(hidden.strip_shown());
}
