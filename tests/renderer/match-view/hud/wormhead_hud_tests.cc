// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's WORMHEAD HUD: the line it draws, and the place it
// takes clear of the game's own text.
#include <wh/ids/sprite_ids.hh>
#include <wh/renderer/match_view/hud/weapon_panel.hh>
#include <wh/renderer/match_view/hud/wormhead_hud.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/rules.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::DrawList;
using wh::renderer::ImageId;
using wh::renderer::ScreenImage;
using wh::renderer::ScreenSprite;
using wh::renderer::SortKey;
using wh::renderer::WorldImage;
using wh::renderer::match_view::BoardPictures;
using wh::renderer::match_view::HudColour;
using wh::renderer::match_view::HudLook;
using wh::renderer::match_view::LineText;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TextRequest;
using wh::renderer::match_view::TextResult;
using wh::renderer::match_view::WormheadHudScene;

namespace {

constexpr ImageId PHASE_IMAGE{7};
constexpr ImageId OTHER_IMAGE{8};
constexpr std::int32_t SCREEN_HEIGHT = 480;
constexpr std::int32_t LINE_HEIGHT = 20;
// The height of the board's box in the game's font.
constexpr std::int32_t BOARD_HEIGHT = 25;

// Texts are 6 pixels a character by 20.
class FakePictures final : public BoardPictures {
public:
    std::expected<TextResult, TextImageError> render(LineText text, const TextRequest& request) override {
        which.push_back(text);
        texts.emplace_back(request.text);
        slot = request.slot;
        background = request.background;
        border = request.border;
        alpha = request.alpha;
        if (fail) {
            return std::unexpected(*fail);
        }

        return TextResult{
            .image = PHASE_IMAGE, .width = static_cast<std::int32_t>(request.text.size()) * 6, .height = LINE_HEIGHT};
    }

    void restart(LineText /*text*/) override {}

    std::vector<LineText> which;
    std::vector<std::string> texts;
    std::int32_t slot = 0;
    std::int32_t background = 0;
    std::int32_t border = 0;
    std::int32_t alpha = 0;
    std::optional<TextImageError> fail;
};

WormheadHudScene a_line() {
    return {.phase = "Recording", .screen_height = SCREEN_HEIGHT, .background = 8, .border = 7};
}

// A text of the game's, `width` by `height`, its left edge and top at (`left`,
// `top`) of a view 640 wide.
ScreenImage text_at(std::int32_t left, std::int32_t top, std::int32_t width, std::int32_t height) {
    return {.key = SortKey{0},
            .x = Fixed::from_int(left + (width / 2) - 320),
            .y = Fixed::from_int(top + (height / 2) - (SCREEN_HEIGHT / 2)),
            .image = OTHER_IMAGE,
            .source_top = 0,
            .source_right = width,
            .source_bottom = height,
            .blit_flags = 0};
}

// The instant replay's "R", its middle 55 down the view and `x` across it.
ScreenSprite replay_mark(std::int32_t x) {
    return {.key = SortKey{-2},
            .x = Fixed::from_int(x - 320),
            .y = Fixed::from_int(55 - (SCREEN_HEIGHT / 2)),
            .sprite = std::to_underlying(wh::ids::Sprite::REPLAY),
            .phase = 0};
}

// How far down the view the line's top is, drawn over `list`.
std::int32_t top_over(DrawList list) {
    FakePictures pictures;
    REQUIRE(wh::renderer::match_view::draw_wormhead_hud(a_line(), pictures, list).has_value());
    const auto& line = std::get<ScreenImage>(list.records().back());
    REQUIRE(line.image == PHASE_IMAGE);
    return line.y.whole() + (SCREEN_HEIGHT / 2) - (line.source_bottom / 2);
}

}  // namespace

TEST_CASE("WORMHEAD's HUD reads its words, and the board's colours and height from the look", "[hud][wormhead]") {
    const auto match = std::make_unique<wh::sim::MatchState>();
    match->settings.logic_version = wh::sim::WORMHEAD_LOGIC_VERSION;
    HudLook look;
    look.view_height = 400;
    look.palette.at(static_cast<std::size_t>(HudColour::BACKGROUND)) = 21;
    look.palette.at(static_cast<std::size_t>(HudColour::TEXT_BORDER)) = 22;
    const WormheadHudScene scene = wh::renderer::match_view::wormhead_hud_scene(*match, look, "Waiting for the others");
    CHECK(scene.phase == "Waiting for the others");
    CHECK(scene.screen_height == 400);
    CHECK(scene.background == 21);
    CHECK(scene.border == 22);

    // The newest logic version the original game plays.
    match->settings.logic_version = 500;
    CHECK(wh::renderer::match_view::wormhead_hud_scene(*match, look, "Waiting for the others").phase.empty());
}

TEST_CASE("WORMHEAD's line is boxed in the plain font, centred under the board's line", "[hud][wormhead]") {
    FakePictures pictures;
    DrawList list;
    REQUIRE(wh::renderer::match_view::draw_wormhead_hud(a_line(), pictures, list).has_value());
    REQUIRE(list.records().size() == 1);
    CHECK(std::get<ScreenImage>(list.records()[0]) == ScreenImage{.key = SortKey{0},
                                                                  .x = Fixed{},
                                                                  .y = Fixed::from_int(41 + 10 - 240),
                                                                  .image = PHASE_IMAGE,
                                                                  .source_top = 0,
                                                                  .source_right = 54,
                                                                  .source_bottom = LINE_HEIGHT,
                                                                  .blit_flags = 0});
    CHECK(pictures.which == std::vector{LineText::WORMHEAD_PHASE});
    CHECK(pictures.texts == std::vector<std::string>{"Recording"});
    CHECK(pictures.slot == 6);
    CHECK(pictures.background == 8);
    CHECK(pictures.border == 7);
    CHECK(pictures.alpha == 0x10000);
}

TEST_CASE("without words WORMHEAD's HUD draws nothing and makes no picture", "[hud][wormhead]") {
    FakePictures pictures;
    DrawList list;
    WormheadHudScene scene = a_line();
    scene.phase.clear();
    REQUIRE(wh::renderer::match_view::draw_wormhead_hud(scene, pictures, list).has_value());
    CHECK(list.records().empty());
    CHECK(pictures.texts.empty());
}

TEST_CASE("a line that can't be made is refused, with nothing drawn", "[hud][wormhead]") {
    FakePictures pictures;
    pictures.fail = TextImageError::NO_FONT;
    DrawList list;
    const auto refused = wh::renderer::match_view::draw_wormhead_hud(a_line(), pictures, list);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == TextImageError::NO_FONT);
    CHECK(list.records().empty());
}

TEST_CASE("WORMHEAD's line stays in its place beside and below the game's text", "[hud][wormhead]") {
    DrawList list;
    list.push(text_at(220, 3, 200, BOARD_HEIGHT));   // the board's line
    list.push(text_at(220, 13, 200, BOARD_HEIGHT));  // pushed down by the instant replay
    list.push(text_at(15, 41, 80, LINE_HEIGHT));     // a text at the left
    list.push(text_at(220, 61, 200, LINE_HEIGHT));   // one just under it
    list.push(replay_mark(55));
    list.push(ScreenSprite{.key = SortKey{0}, .x = Fixed{}, .y = Fixed::from_int(51 - 240), .sprite = 1, .phase = 0});
    // What is placed in the world moves under it, and is no text of the HUD's.
    list.push(WorldImage{.key = SortKey{0},
                         .x = Fixed{},
                         .y = Fixed::from_int(51 - 240),
                         .image = OTHER_IMAGE,
                         .source_right = 40,
                         .source_bottom = LINE_HEIGHT,
                         .blit_flags = 0});
    CHECK(top_over(list) == 41);
}

TEST_CASE("WORMHEAD's line makes way for a board of two lines and a ready prompt", "[hud][wormhead]") {
    DrawList board;
    board.push(text_at(220, 4, 200, 2 * BOARD_HEIGHT));
    CHECK(top_over(board) == 56);

    DrawList prompt;
    prompt.push(text_at(220, 53, 200, LINE_HEIGHT));
    CHECK(top_over(prompt) == 75);

    // Under the board it would cover the prompt, whichever was drawn first.
    DrawList both;
    both.push(text_at(220, 53, 200, LINE_HEIGHT));
    both.push(text_at(220, 4, 200, 2 * BOARD_HEIGHT));
    CHECK(top_over(both) == 75);
}

TEST_CASE("WORMHEAD's line goes under the replay's \"R\" and clock where the view is too narrow", "[hud][wormhead]") {
    DrawList list;
    list.push(replay_mark(290));
    CHECK(top_over(list) == 87);
    list.push(text_at(250, 93, 80, LINE_HEIGHT));
    CHECK(top_over(list) == 115);
}

TEST_CASE("WORMHEAD's line stays in its place over an open weapon panel on a narrow view", "[hud][wormhead]") {
    constexpr std::int32_t WIDTH = 320;
    constexpr std::int32_t HEIGHT = 240;
    constexpr std::int32_t TOP = 41;
    // The panel's picture (wh-controls' WeaponPanel): 29 a row, and 24 more for
    // the grid's edges and the weapon's name along the foot.
    constexpr std::int32_t PANEL_WIDTH = 177;
    constexpr std::int32_t ROW_HEIGHT = 29;
    constexpr std::int32_t NAME_HEIGHT = 24;
    for (const std::int32_t rows : {5, 13}) {
        CAPTURE(rows);
        const std::int32_t panel_height = (rows * ROW_HEIGHT) + NAME_HEIGHT;
        DrawList list;
        wh::renderer::match_view::draw_weapon_panel({.slide = Fixed::ONE_RAW,
                                                     .width = PANEL_WIDTH,
                                                     .height = panel_height,
                                                     .image = OTHER_IMAGE,
                                                     .screen_width = WIDTH,
                                                     .screen_height = HEIGHT},
                                                    list);
        const ScreenImage panel = std::get<ScreenImage>(list.records().front());

        FakePictures pictures;
        WormheadHudScene scene = a_line();
        scene.phase = "Waiting for the others";
        scene.screen_height = HEIGHT;
        REQUIRE(wh::renderer::match_view::draw_wormhead_hud(scene, pictures, list).has_value());
        const ScreenImage line = std::get<ScreenImage>(list.records().back());
        REQUIRE(line.image == PHASE_IMAGE);
        CHECK(line.y == Fixed::from_int(TOP + (LINE_HEIGHT / 2) - (HEIGHT / 2)));

        // They meet, the words are in front, and the weapon's name along the
        // panel's foot is clear of them.
        CHECK(line.source_right / 2 > panel.x.whole() - (PANEL_WIDTH / 2));
        CHECK(std::to_underlying(line.key) < std::to_underlying(panel.key));
        CHECK(line.y.whole() + (LINE_HEIGHT / 2) < panel.y.whole() + (panel_height / 2) - NAME_HEIGHT);
    }
}
