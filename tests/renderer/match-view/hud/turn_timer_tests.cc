// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::draw_turn_timer: the clock, its limit and the game
// speed at the top, then for a shown team the phase, the box and its
// countdowns.
#include <wh/renderer/match_view/hud/turn_timer.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::ScreenImage;
using wh::renderer::SortKey;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TextRequest;
using wh::renderer::match_view::TextResult;
using wh::renderer::match_view::TimerText;
using wh::renderer::match_view::TurnTimerScene;
using wh::renderer::match_view::TurnTimerState;

namespace {

constexpr ImageId BOX_ID{900};

// Each text is 6 pixels a character by 10; its picture is numbered by kind.
class FakePictures final : public wh::renderer::match_view::TurnTimerPictures {
public:
    struct Drawn {
        TimerText which;
        std::string text;
        std::int32_t slot;
        std::int32_t background;
        std::int32_t border;
    };

    std::expected<TextResult, TextImageError> render(TimerText which, const TextRequest& request) override {
        drawn.push_back({which, std::string(request.text), request.slot, request.background, request.border});

        if (fail_on && *fail_on == which) {
            return std::unexpected(TextImageError::NO_FONT);
        }

        return TextResult{.image = ImageId{static_cast<std::uint32_t>(which) + 1},
                          .width = static_cast<std::int32_t>(request.text.size()) * 6,
                          .height = 10};
    }

    wh::renderer::IndexedSurface& box() override { return box_; }

    [[nodiscard]] ImageId box_image() const override { return BOX_ID; }

    std::vector<Drawn> drawn;
    std::optional<TimerText> fail_on;

private:
    wh::renderer::IndexedSurface box_{8, 6};
};

std::vector<ScreenImage> run(const TurnTimerScene& scene, FakePictures& pictures, TurnTimerState& state) {
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_turn_timer(scene, state, pictures, list).has_value());
    std::vector<ScreenImage> images;

    for (const auto& record : list.records()) {
        images.push_back(std::get<ScreenImage>(record));
    }

    return images;
}

TurnTimerScene plain() {
    return {
        .screen_width = 640, .screen_height = 480, .background = 3, .clock_border = 4, .match_frames = 180000 + 3000};
}

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

}  // namespace

TEST_CASE("without a shown team only the clock is drawn", "[hud][turn-timer]") {
    FakePictures pictures;
    TurnTimerState state;
    const std::vector<ScreenImage> images = run(plain(), pictures, state);
    REQUIRE(images.size() == 1);
    REQUIRE(pictures.drawn.size() == 1);
    CHECK(pictures.drawn[0].text == "01:01");
    CHECK(pictures.drawn[0].slot == 7);
    CHECK(pictures.drawn[0].background == 3);
    CHECK(pictures.drawn[0].border == 4);
    // 0x26 - 320 across, 240 - 0x41 down.
    CHECK(images[0] == ScreenImage{.key = SortKey{-1},
                                   .x = px(38 - 320),
                                   .y = px(240 - 65),
                                   .image = ImageId{1},
                                   .source_top = 0,
                                   .source_right = 30,
                                   .source_bottom = 10,
                                   .blit_flags = 0});
}

TEST_CASE("the clock's limit and the game speed sit above it", "[hud][turn-timer]") {
    FakePictures pictures;
    TurnTimerState state;
    TurnTimerScene scene = plain();
    scene.clock_limit = 3000;
    scene.speed = 0x18000;
    scene.lowered = true;
    const std::vector<ScreenImage> images = run(scene, pictures, state);
    REQUIRE(pictures.drawn.size() == 3);
    CHECK(pictures.drawn[0].which == TimerText::CLOCK_LIMIT);
    CHECK(pictures.drawn[0].text == "00:01");
    CHECK(pictures.drawn[1].text == "1.500\xD7");
    CHECK(images[0].y == px(240 - 10 - 86));
    CHECK(images[1].y == px(240 - 42 - 10 - 65));
    CHECK(images[2].y == px(240 - 10 - 65));
    // A limit switched off is not drawn, nor is one at 0 (below, with the
    // speed under the clock's own height).
    FakePictures hidden;
    scene.clock_limit_off = 1;
    REQUIRE(run(scene, hidden, state).size() == 2);
    FakePictures zero;
    scene.clock_limit_off = 0;
    scene.clock_limit = 0;
    const std::vector<ScreenImage> shown = run(scene, zero, state);
    REQUIRE(shown.size() == 2);
    CHECK(shown[0].y == px(240 - 21 - 10 - 65));
}

TEST_CASE("the precise clock counts frames to the part of a second", "[hud][turn-timer]") {
    CHECK(wh::renderer::match_view::precise_clock_text(180000 + 3000 * 2 + 50 * 3 + 25, 0, 2) == "01:02:03.50");
    CHECK(wh::renderer::match_view::precise_clock_text(25, 0x8000, 3) == "00:00:00.510");
    CHECK(wh::renderer::match_view::precise_clock_text(1, 0, 4) == "00:00:00.0200");
    // A negative part is divided as an unsigned 64-bit number.
    CHECK(wh::renderer::match_view::precise_clock_text(0, -1, 2) == "00:00:00.-1202590843");
}

TEST_CASE("the speed is rounded half away from zero", "[hud][turn-timer]") {
    CHECK(wh::renderer::match_view::speed_text(0x400, true) == "0.01563\xD7");
    CHECK(wh::renderer::match_view::speed_text(-0x10000, false) == "-1.000\xD7");
}

TEST_CASE("a shown team's box is drawn once per team, with the countdown in it", "[hud][turn-timer]") {
    FakePictures pictures;
    TurnTimerState state;
    TurnTimerScene scene = plain();
    scene.shown_team = 2;
    scene.team_border = 9;
    scene.turn_ms = 12345;
    scene.slide = 0x8000;
    std::vector<ScreenImage> images = run(scene, pictures, state);
    CHECK(state.box_team == 2);
    CHECK(pictures.box().at(1, 1) == 9);
    CHECK(pictures.box().at(0, 0) == 0);
    CHECK(pictures.box().at(3, 3) == 3);
    REQUIRE(images.size() == 3);
    CHECK(images[1].image == BOX_ID);
    CHECK(images[1].key == SortKey{1});
    CHECK(images[1].y == px(240 - 30 + 30));
    CHECK(pictures.drawn.back().text == "13");
    CHECK(images[2].y == px(240 - 30 + 30 + 1));
    // The same team again keeps the box as it is.
    pictures.box().put_pixel(1, 1, 5);
    static_cast<void>(run(scene, pictures, state));
    CHECK(pictures.box().at(1, 1) == 5);
}

TEST_CASE("the countdown blinks in its last five seconds", "[hud][turn-timer]") {
    TurnTimerScene scene = plain();
    scene.shown_team = 1;
    scene.current_team = 1;
    const auto slot_for = [&](std::int32_t ms, bool held_turn, bool active) {
        FakePictures pictures;
        TurnTimerState state;
        scene.turn_ms = ms;
        scene.blink_held_turn = held_turn;
        scene.worm_turn_active = active;
        static_cast<void>(run(scene, pictures, state));
        return pictures.drawn.back().slot;
    };
    CHECK(slot_for(0, false, false) == 0);
    CHECK(slot_for(4500, false, false) == 6);
    CHECK(slot_for(4750, false, false) == 0);
    CHECK(slot_for(4750, true, true) == 8);
    CHECK(slot_for(4500, true, true) == 7);
    CHECK(slot_for(9000, true, false) == 6);
    scene.held = true;
    CHECK(slot_for(9000, false, false) == 7);
    scene.held = false;
    scene.current_team = 0;
    CHECK(slot_for(9000, false, false) == 7);
    scene.current_team = 1;

    for (const auto set :
         {+[](TurnTimerScene& s) { s.turn_ended = true; }, +[](TurnTimerScene& s) { s.retreating = true; },
          +[](TurnTimerScene& s) { s.retreat_ms = 1; }}) {
        TurnTimerScene changed = scene;
        set(changed);
        FakePictures pictures;
        TurnTimerState state;
        changed.turn_ms = 9000;
        static_cast<void>(run(changed, pictures, state));
        CHECK(pictures.drawn.back().slot == 7);
    }
}

TEST_CASE("a turn past 32768 seconds counts up to the turn time", "[hud][turn-timer]") {
    TurnTimerScene scene = plain();
    scene.shown_team = 1;
    scene.turn_ms = 32768000;
    FakePictures unlimited;
    TurnTimerState state;
    static_cast<void>(run(scene, unlimited, state));
    CHECK(unlimited.drawn.back().text == "2114715");
    scene.turn_time = 0x8001;
    FakePictures limited;
    static_cast<void>(run(scene, limited, state));
    CHECK(limited.drawn.back().text == "1");
    scene.precise = true;
    FakePictures precise;
    static_cast<void>(run(scene, precise, state));
    CHECK(precise.drawn.back().which == TimerText::COUNTDOWN_TENTHS);
}

TEST_CASE("the phase readout fills its leading spaces with dashes", "[hud][turn-timer]") {
    TurnTimerScene scene = plain();
    scene.shown_team = 1;
    scene.lowered = true;
    scene.phase_value = 42;
    scene.slide = 2;
    scene.team_border = 11;
    FakePictures pictures;
    TurnTimerState state;
    const std::vector<ScreenImage> images = run(scene, pictures, state);
    CHECK(pictures.drawn[1].which == TimerText::PHASE);
    CHECK(pictures.drawn[1].text == "---42");
    CHECK(pictures.drawn[1].border == 11);
    CHECK(images[1].x == Fixed::from_raw((176 - (320 << 16) - 0x320000) & ~0xFFFF));  // whole pixels
    scene.precise = true;
    scene.phase_value = 123456;
    FakePictures precise;
    const std::vector<ScreenImage> moved = run(scene, precise, state);
    CHECK(precise.drawn[1].text == "123456");
    CHECK(moved[1].x == Fixed::from_raw((176 + 40 - (320 << 16) - 0x320000) & ~0xFFFF));
}

TEST_CASE("precise clocks show the retreat, the sudden death and the turn with tenths", "[hud][turn-timer]") {
    TurnTimerScene scene = plain();
    scene.precise = true;
    scene.shown_team = 1;
    scene.current_team = 1;
    scene.retreat_ms = 2345;
    scene.resolution = 2;
    FakePictures retreat;
    TurnTimerState state;
    const std::vector<ScreenImage> images = run(scene, retreat, state);
    CHECK(retreat.drawn[retreat.drawn.size() - 2].text == "2");
    CHECK(retreat.drawn.back().text == "34");
    CHECK(images[images.size() - 3].key == SortKey{3});
    // Retreating or ending the turn, the retreat is not shown.
    scene.turn_ending = true;
    scene.sudden_death_ms = 61500;
    scene.turn_ms = 7250;
    FakePictures sudden;
    const std::vector<ScreenImage> both = run(scene, sudden, state);
    const auto at = [&](std::size_t from_end) { return sudden.drawn[sudden.drawn.size() - from_end]; };
    CHECK(at(4).which == TimerText::SUDDEN_DEATH);
    CHECK(at(4).text == "01:01");
    CHECK(at(3).text == "50");
    CHECK(at(2).text == "7");
    CHECK(at(1).text == "25");
    CHECK(both.back().y == px(240 - 30 - 5));  // the box held up while a retreat is timed
    // A retreat under way holds the box up and hides the retreat's seconds.
    scene.turn_ending = false;
    scene.retreating = true;
    FakePictures retreating;
    const std::vector<ScreenImage> held = run(scene, retreating, state);
    CHECK(held[held.size() - 3].y == px(240 - 30));
    CHECK(retreating.drawn.back().text == "25");
    scene.retreating = false;
    scene.turn_ending = true;
    scene.slide_target = 1;
    FakePictures still;
    static_cast<void>(run(scene, still, state));
    scene.slide_target = 0;
    scene.slide = -5;
    scene.retreat_ms = 0;
    scene.turn_ending = false;
    FakePictures clamped;
    static_cast<void>(run(scene, clamped, state));
}

TEST_CASE("a plain sudden-death clock rounds up and lifts the countdown", "[hud][turn-timer]") {
    TurnTimerScene scene = plain();
    scene.shown_team = 1;
    scene.sudden_death_clock = true;
    scene.sudden_death_ms = 1;
    scene.turn_ms = 1500;
    FakePictures pictures;
    TurnTimerState state;
    const std::vector<ScreenImage> images = run(scene, pictures, state);
    CHECK(pictures.drawn[pictures.drawn.size() - 2].text == "00:01");
    CHECK(pictures.drawn.back().text == "2");
    CHECK(images.back().y == px(240 + 30 - 5));
}

TEST_CASE("a text the pictures refuse stops the clock", "[hud][turn-timer]") {
    TurnTimerScene scene = plain();
    scene.shown_team = 1;
    scene.clock_limit = 1;
    scene.speed = 0;
    scene.lowered = true;
    scene.sudden_death_clock = true;

    for (const TimerText which : {TimerText::CLOCK_LIMIT, TimerText::SPEED, TimerText::CLOCK, TimerText::PHASE,
                                  TimerText::SUDDEN_DEATH, TimerText::COUNTDOWN}) {
        FakePictures pictures;
        pictures.fail_on = which;
        TurnTimerState state;
        wh::renderer::DrawList list;
        CHECK(wh::renderer::match_view::draw_turn_timer(scene, state, pictures, list) ==
              std::unexpected(TextImageError::NO_FONT));
    }

    scene.precise = true;

    for (const TimerText which :
         {TimerText::SUDDEN_DEATH, TimerText::SUDDEN_DEATH_TENTHS, TimerText::COUNTDOWN, TimerText::COUNTDOWN_TENTHS}) {
        FakePictures pictures;
        pictures.fail_on = which;
        TurnTimerState state;
        wh::renderer::DrawList list;
        CHECK(wh::renderer::match_view::draw_turn_timer(scene, state, pictures, list) ==
              std::unexpected(TextImageError::NO_FONT));
    }
}
