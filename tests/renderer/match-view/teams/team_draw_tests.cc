// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's team drawing: the utilities' strip, the mark and
// target cursor, and the ready prompt.
#include <wh/renderer/match_view/teams/team_draw.hh>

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
using wh::renderer::WorldImage;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::StripSize;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TextRequest;
using wh::renderer::match_view::TextResult;

namespace {

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

// A 32 by 32 icon of `colour`.
struct Icon {
    explicit Icon(std::uint8_t colour) : pixels(std::size_t{32} * 32, colour) {}

    [[nodiscard]] wh::renderer::ImageView view() const {
        return {.width = 32, .height = 32, .stride = 32, .pixels = pixels};
    }

    std::vector<std::uint8_t> pixels;
};

class FakePicture final : public wh::renderer::match_view::ReadyPicture {
public:
    std::expected<TextResult, TextImageError> render(const TextRequest& request) override {
        asked.emplace_back(std::string(request.text), request.slot);

        if (fail) {
            return std::unexpected(*fail);
        }

        return TextResult{.image = ImageId{5}, .width = 40, .height = 12};
    }

    std::vector<std::pair<std::string, std::int32_t>> asked;
    std::optional<TextImageError> fail;
};

// The match's strip, bordered in 4 around 2.
struct Strip {
    wh::renderer::IndexedSurface picture{wh::renderer::match_view::STRIP_WIDTH, wh::renderer::match_view::STRIP_HEIGHT};
    wh::renderer::match_view::StripState state;
    wh::renderer::match_view::StripColours colours{.border = 4, .inside = 2};
};

std::optional<StripSize> composed(Strip& strip, std::uint32_t mask, const wh::renderer::match_view::StripIcons& icons) {
    const auto size = wh::renderer::match_view::compose_strip(strip.picture, strip.state, mask, icons, strip.colours);
    REQUIRE(size.has_value());
    return *size;
}

const WorldSprite& sprite_at(const wh::renderer::DrawList& list, std::size_t index) {
    return std::get<WorldSprite>(list.records()[index]);
}

}  // namespace

TEST_CASE("the strip boxes the icons its mask picks and keeps them", "[teams][strip]") {
    const Icon first(7);
    const Icon third(9);
    wh::renderer::match_view::StripIcons icons{};
    icons[0] = first.view();
    icons[2] = third.view();
    Strip strip;
    CHECK(composed(strip, 0, icons) == std::optional<StripSize>{});
    REQUIRE(composed(strip, 0b111, icons) == std::optional(StripSize{.width = 58, .height = 30}));
    const auto& picture = strip.picture;
    CHECK(picture.at(0, 0) == 0);
    CHECK(picture.at(1, 0) == 4);
    CHECK(picture.at(0, 1) == 4);
    CHECK(picture.at(57, 29) == 0);
    CHECK(picture.at(56, 29) == 4);
    CHECK(picture.at(1, 1) == 7);
    CHECK(picture.at(29, 1) == 9);
    CHECK(picture.at(60, 10) == 0);
    // The same mask is the same picture, drawn no more.
    REQUIRE(composed(strip, 0b111, wh::renderer::match_view::StripIcons{}) ==
            std::optional(StripSize{.width = 58, .height = 30}));
    REQUIRE(composed(strip, 0b100, icons) == std::optional(StripSize{.width = 30, .height = 30}));
    CHECK(strip.picture.at(1, 1) == 9);
    CHECK(strip.picture.at(29, 15) == 4);
    CHECK(strip.picture.at(1, 0) == 4);

    const std::vector<std::uint8_t> short_pixels(10, 1);
    icons[1] = wh::renderer::ImageView{.width = 32, .height = 32, .stride = 32, .pixels = short_pixels};
    CHECK(wh::renderer::match_view::compose_strip(strip.picture, strip.state, 0b010, icons, strip.colours) ==
          std::unexpected(wh::renderer::BlitFault::SOURCE_OUTSIDE));
}

TEST_CASE("the strip slides in to the screen's centre", "[teams][strip]") {
    const Icon icon(7);
    wh::renderer::match_view::StripIcons icons{};
    icons[3] = icon.view();
    Strip strip;
    wh::renderer::DrawList list;
    wh::renderer::match_view::TeamStripScene team{
        .slide = 0x8000, .flags = 0b1000, .screen_width = 640, .screen_height = 480, .image = ImageId{3}};
    REQUIRE(wh::renderer::match_view::draw_team_strip(team, strip.picture, strip.state, icons, strip.colours, list)
                .has_value());
    REQUIRE(list.records().size() == 1);
    // Half in: 30 pixels wide plus 30, halved, right of 320 - 15 - 10.
    CHECK(std::get<ScreenImage>(list.records()[0]) == ScreenImage{.key = SortKey{3},
                                                                  .x = px(325),
                                                                  .y = px(202),
                                                                  .image = ImageId{3},
                                                                  .source_top = 0,
                                                                  .source_right = 30,
                                                                  .source_bottom = 30,
                                                                  .blit_flags = 1});
    team.flags = 0;
    REQUIRE(wh::renderer::match_view::draw_team_strip(team, strip.picture, strip.state, icons, strip.colours, list)
                .has_value());
    team.slide = 0;
    team.flags = 0b1000;
    REQUIRE(wh::renderer::match_view::draw_team_strip(team, strip.picture, strip.state, icons, strip.colours, list)
                .has_value());
    CHECK(list.records().size() == 1);
    team.slide = 0x10000;
    team.flags = 0b0100;
    const std::vector<std::uint8_t> short_pixels(10, 1);
    icons[2] = wh::renderer::ImageView{.width = 32, .height = 32, .stride = 32, .pixels = short_pixels};
    CHECK(wh::renderer::match_view::draw_team_strip(team, strip.picture, strip.state, icons, strip.colours, list) ==
          std::unexpected(wh::renderer::BlitFault::SOURCE_OUTSIDE));
}

TEST_CASE("a team marks its worm and draws its cursor around the target", "[teams][cursor]") {
    wh::renderer::match_view::TeamCursorScene team{.marked = true,
                                                   .mark_x = px(10),
                                                   .mark_y = px(20),
                                                   .mark_phase = 9,
                                                   .colour = 2,
                                                   .aiming = true,
                                                   .cursor_x = px(100),
                                                   .cursor_y = px(200),
                                                   .view_x = px(300),
                                                   .angle = 0x4000};
    wh::renderer::DrawList list;
    CHECK(wh::renderer::match_view::draw_team_cursor(team, list) == 200);
    REQUIRE(list.records().size() == 2);
    CHECK(list.readable()[0] == 1);
    CHECK(list.readable()[1] == 1);
    CHECK(sprite_at(list, 0) ==
          WorldSprite{.key = SortKey{0x18001}, .x = px(10), .y = px(20), .sprite = 40, .phase = 9});
    CHECK(sprite_at(list, 1) ==
          WorldSprite{.key = SortKey{0x18000}, .x = px(84), .y = px(200), .sprite = 34, .phase = 0x4000});

    team.sound_held = true;
    team.view_x = px(100);
    CHECK(wh::renderer::match_view::draw_team_cursor(team, list) == -200);
    CHECK(sprite_at(list, 3).sprite == (0x8000000 | 34));

    team.aiming = false;
    team.placing = true;
    team.marked = false;
    CHECK(wh::renderer::match_view::draw_team_cursor(team, list) == -200);
    CHECK(sprite_at(list, 4).sprite == 34);
    team.placing = false;
    CHECK(wh::renderer::match_view::draw_team_cursor(team, list) == 0);
    team.hidden = true;
    team.marked = true;
    CHECK(wh::renderer::match_view::draw_team_cursor(team, list) == 0);
    CHECK(list.records().size() == 5);
}

TEST_CASE("Teleport outlines the worm, a girder shows its preview", "[teams][cursor]") {
    wh::renderer::match_view::TeamCursorScene team{.mark_phase = 41,
                                                   .colour = 1,
                                                   .aiming = true,
                                                   .cursor_x = px(100),
                                                   .cursor_y = px(200),
                                                   .view_x = px(50),
                                                   .weapon = wh::ids::Weapon::TELEPORT,
                                                   .worm_awaiting_spawn = true,
                                                   .picture = {.image = ImageId{8}, .width = 60, .height = 20}};
    wh::renderer::DrawList list;
    CHECK(wh::renderer::match_view::draw_team_cursor(team, list) == -200);
    REQUIRE(list.records().size() == 2);
    CHECK(list.readable()[0] == 1);
    CHECK(list.readable()[1] == 1);
    CHECK(sprite_at(list, 0) ==
          WorldSprite{.key = SortKey{0x40001}, .x = px(100), .y = px(200), .sprite = 0xB9, .phase = 10});
    team.logic_version = -3;
    static_cast<void>(wh::renderer::match_view::draw_team_cursor(team, list));
    CHECK(list.records().size() == 3);
    team.worm_awaiting_spawn = false;
    static_cast<void>(wh::renderer::match_view::draw_team_cursor(team, list));
    CHECK(list.records().size() == 4);

    team.weapon = wh::ids::Weapon::GIRDER;
    static_cast<void>(wh::renderer::match_view::draw_team_cursor(team, list));
    REQUIRE(list.records().size() == 5);
    CHECK(std::get<WorldImage>(list.records()[4]) == WorldImage{.key = SortKey{0x40001},
                                                                .x = px(100),
                                                                .y = px(200),
                                                                .image = ImageId{8},
                                                                .source_right = 60,
                                                                .source_bottom = 20,
                                                                .blit_flags = 0});
    team.weapon = wh::ids::Weapon::BRIDGEKIT;
    team.preview = 2;
    static_cast<void>(wh::renderer::match_view::draw_team_cursor(team, list));
    CHECK(list.records().size() == 7);
}

TEST_CASE("the ready prompt counts down in seconds, blinking", "[teams][ready]") {
    wh::renderer::match_view::ReadyPromptScene team{.countdown_ms = 2001,
                                                    .frame_count = 25,
                                                    .colour = 3,
                                                    .team_name = "Reds",
                                                    .ready_label = "Ready?",
                                                    .background = 1,
                                                    .border = 2,
                                                    .screen_height = 480};
    CHECK(wh::renderer::match_view::ready_text(team) == "Reds : 3 Ready?");
    FakePicture picture;
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_ready_prompt(team, picture, list).has_value());
    CHECK(picture.asked[0].second == 3);
    CHECK(std::get<ScreenImage>(list.records()[0]) == ScreenImage{.key = SortKey{0},
                                                                  .x = px(0),
                                                                  .y = px(-176),
                                                                  .image = ImageId{5},
                                                                  .source_top = 0,
                                                                  .source_right = 40,
                                                                  .source_bottom = 12,
                                                                  .blit_flags = 0});
    team.frame_count = 0;
    REQUIRE(wh::renderer::match_view::draw_ready_prompt(team, picture, list).has_value());
    CHECK(picture.asked[1].second == 6);
    team.countdown_ms = 0;
    REQUIRE(wh::renderer::match_view::draw_ready_prompt(team, picture, list).has_value());
    CHECK(list.records().size() == 2);
    team.countdown_ms = 1;
    picture.fail = TextImageError::NO_FONT;
    CHECK(wh::renderer::match_view::draw_ready_prompt(team, picture, list) == std::unexpected(TextImageError::NO_FONT));
}
