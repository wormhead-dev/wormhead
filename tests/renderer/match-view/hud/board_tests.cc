// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::draw_board and draw_replay_clock: the board's line
// at the top, and the replay's "R" and time left while the replay clock slides
// in.
#include <wh/renderer/match_view/hud/board.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::ScreenImage;
using wh::renderer::ScreenSprite;
using wh::renderer::SortKey;
using wh::renderer::match_view::BoardScene;
using wh::renderer::match_view::LineText;
using wh::renderer::match_view::ReplayClockScene;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TextRequest;
using wh::renderer::match_view::TextResult;

namespace {

// Texts are 4 pixels a character by 10.
class FakePictures final : public wh::renderer::match_view::BoardPictures {
public:
    std::expected<TextResult, TextImageError> render(LineText text, const TextRequest& request) override {
        drawn.push_back(
            {text, std::string(request.text), request.slot, request.background, request.border, request.alpha});

        if (fail) {
            return std::unexpected(*fail);
        }

        return TextResult{.image = ImageId{text == LineText::BOARD ? 1U : 2U},
                          .width = static_cast<std::int32_t>(request.text.size()) * 4,
                          .height = 10};
    }

    void restart(LineText text) override { restarted.push_back(text); }

    struct Drawn {
        LineText text;
        std::string string;
        std::int32_t slot;
        std::int32_t background;
        std::int32_t border;
        std::int32_t alpha;
    };

    std::vector<Drawn> drawn;
    std::vector<LineText> restarted;
    std::optional<TextImageError> fail;
};

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

BoardScene a_line() {
    return {.showing = true,
            .text = "Hello",
            .slot = 3,
            .fade = 0x8000,
            .background = 7,
            .border = 9,
            .screen_height = 400,
            .replay_slide = 0};
}

}  // namespace

TEST_CASE("the board's line sits at the top, faded, and moves down for the replay clock", "[hud][board]") {
    FakePictures pictures;
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_board(a_line(), pictures, list).has_value());
    REQUIRE(list.records().size() == 1);
    CHECK(std::get<ScreenImage>(list.records()[0]) ==
          ScreenImage{.key = SortKey{0},
                      .x = px(0),
                      .y = Fixed::from_raw((0x38000 - (200 << 16) + (5 << 16)) & ~0xFFFF),
                      .image = ImageId{1},
                      .source_top = 0,
                      .source_right = 20,
                      .source_bottom = 10,
                      .blit_flags = 0});
    CHECK(pictures.drawn[0].alpha == 0x8000);
    CHECK(pictures.drawn[0].slot == 3);
    BoardScene sliding = a_line();
    sliding.replay_slide = 0x10000;
    wh::renderer::DrawList moved;
    REQUIRE(wh::renderer::match_view::draw_board(sliding, pictures, moved).has_value());
    CHECK(std::get<ScreenImage>(moved.records()[0]).y.raw() ==
          std::get<ScreenImage>(list.records()[0]).y.raw() + 0xA0000);
}

TEST_CASE("a team's line is drawn but not shown while its team is not", "[hud][board]") {
    FakePictures pictures;
    BoardScene scene = a_line();
    scene.team_only = true;
    wh::renderer::DrawList hidden;
    REQUIRE(wh::renderer::match_view::draw_board(scene, pictures, hidden).has_value());
    CHECK(hidden.records().empty());
    CHECK(pictures.drawn.size() == 1);
    scene.team_shown = true;
    wh::renderer::DrawList shown;
    REQUIRE(wh::renderer::match_view::draw_board(scene, pictures, shown).has_value());
    CHECK(shown.records().size() == 1);
    scene.showing = false;
    wh::renderer::DrawList none;
    REQUIRE(wh::renderer::match_view::draw_board(scene, pictures, none).has_value());
    CHECK(none.records().empty());
    CHECK(pictures.drawn.size() == 2);
}

TEST_CASE("a line the board has just taken restarts its picture before it is drawn", "[hud][board]") {
    FakePictures pictures;
    BoardScene scene = a_line();
    scene.line_started = true;
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_board(scene, pictures, list).has_value());
    CHECK(pictures.restarted == std::vector<LineText>{LineText::BOARD});
    CHECK(pictures.drawn.size() == 1);
    // Restarted even when the board then shows nothing.
    scene.showing = false;
    REQUIRE(wh::renderer::match_view::draw_board(scene, pictures, list).has_value());
    CHECK(pictures.restarted.size() == 2);
    CHECK(pictures.drawn.size() == 1);
}

TEST_CASE("the replay clock counts down to the replay's frame, its leading zeros dashed", "[hud][board]") {
    CHECK(wh::renderer::match_view::replay_clock_text(0, (50 * 75) + 25) == "-1:15.50");
    CHECK(wh::renderer::match_view::replay_clock_text(0, 50 * 5) == "--;-5.00");
    CHECK(wh::renderer::match_view::replay_clock_text(0, 50 * 610) == "10:10.00");
    CHECK(wh::renderer::match_view::replay_clock_text(100, 100) == "--;-0.00");
    // The hundredths wrap to 32 bits before they are divided.
    CHECK(wh::renderer::match_view::replay_clock_text(320378, 274350159) == "5443:54.86");
}

TEST_CASE("the replay clock slides in from the corner with its R", "[hud][board]") {
    FakePictures pictures;
    const ReplayClockScene scene{.replay_slide = 0x8000,
                                 .screen_width = 640,
                                 .screen_height = 480,
                                 .blink = 260,
                                 .match_frames = 0,
                                 .replay_end = 500,
                                 .background = 1,
                                 .border = 2};
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_replay_clock(scene, pictures, list).has_value());
    REQUIRE(list.records().size() == 2);
    const std::int32_t slid = -0x8000 * 110;
    const std::int32_t x = ((110 - 640) << 16) / 2 + slid;
    const std::int32_t y = ((110 - 480) << 16) / 2 + slid;
    CHECK(std::get<ScreenSprite>(list.records()[0]) == ScreenSprite{.key = SortKey{-2},
                                                                    .x = Fixed::from_raw(x & ~0xFFFF),
                                                                    .y = Fixed::from_raw(y & ~0xFFFF),
                                                                    .sprite = 0x252,
                                                                    .phase = 10});
    CHECK(pictures.drawn[0].string == "--;10.00");
    CHECK(pictures.drawn[0].slot == 6);
    CHECK(std::get<ScreenImage>(list.records()[1]).y == Fixed::from_raw((y + 0x300000) & ~0xFFFF));
    ReplayClockScene hidden = scene;
    hidden.replay_slide = 0;
    wh::renderer::DrawList none;
    REQUIRE(wh::renderer::match_view::draw_replay_clock(hidden, pictures, none).has_value());
    CHECK(none.records().empty());
}

TEST_CASE("a text the pictures refuse stops the board and the clock", "[hud][board]") {
    FakePictures pictures;
    pictures.fail = TextImageError::NO_FONT;
    wh::renderer::DrawList list;
    CHECK(wh::renderer::match_view::draw_board(a_line(), pictures, list) == std::unexpected(TextImageError::NO_FONT));
    CHECK(wh::renderer::match_view::draw_replay_clock({.replay_slide = 1}, pictures, list) ==
          std::unexpected(TextImageError::NO_FONT));
}
