// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::draw_team_panel: the alliances' groups and their
// teams' names, bars and flags, swapping, falling and bouncing as the panel's
// lists say.
#include <wh/renderer/match_view/hud/team_panel.hh>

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
using wh::renderer::match_view::TeamBarState;
using wh::renderer::match_view::TeamPanelError;
using wh::renderer::match_view::TeamPanelScene;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TextRequest;
using wh::renderer::match_view::TextResult;
using wh::sim::Standings;
using wh::sim::StandingsList;

namespace {

constexpr std::int32_t LINE = 8;

// Names are 5 pixels a character by 9; bars are 128 by line + 1.
class FakePictures final : public wh::renderer::match_view::TeamPanelPictures {
public:
    FakePictures() {
        for (auto& pixels : bar_pixels_) {
            pixels.assign(std::size_t{128} * static_cast<std::size_t>(LINE + 1), 0);
        }

        for (std::size_t team = 0; team < bars_.size(); ++team) {
            bars_[team].emplace(128, LINE + 1, 128, bar_pixels_[team]);
        }
    }

    std::expected<TextResult, TextImageError> name(std::int32_t team, const TextRequest& request) override {
        names.push_back({team, std::string(request.text), request.slot});

        if (fail) {
            return std::unexpected(*fail);
        }

        return TextResult{.image = ImageId{static_cast<std::uint32_t>(100 + team)},
                          .width = static_cast<std::int32_t>(request.text.size()) * 5,
                          .height = 9};
    }

    wh::renderer::IndexedSurface& bar(std::int32_t team) override {
        return bars_.at(static_cast<std::size_t>(team - 1)).value();
    }

    [[nodiscard]] ImageId bar_image(std::int32_t team) const override {
        return ImageId{static_cast<std::uint32_t>(200 + team)};
    }

    std::optional<wh::renderer::ImageView> flames(std::int32_t which) override {
        asked_flames.push_back(which);

        if (!has_flames) {
            return std::nullopt;
        }

        return wh::renderer::ImageView{
            .width = flame_width, .height = flame_rows, .stride = flame_width, .pixels = flame_pixels};
    }

    struct Named {
        std::int32_t team;
        std::string text;
        std::int32_t slot;
    };

    std::vector<Named> names;
    std::optional<TextImageError> fail;
    std::vector<std::int32_t> asked_flames;
    bool has_flames = true;
    std::int32_t flame_width = 120;
    std::int32_t flame_rows = 12;
    std::vector<std::uint8_t> flame_pixels = std::vector<std::uint8_t>(std::size_t{120} * 12, 33);

private:
    std::array<std::vector<std::uint8_t>, 6> bar_pixels_{};
    std::array<std::optional<wh::renderer::IndexedSurface>, 6> bars_{};
};

StandingsList list_of(std::vector<std::int32_t> entries) {
    StandingsList list;
    list.count = static_cast<std::int32_t>(entries.size());

    for (std::size_t at = 0; at < entries.size(); ++at) {
        list.entries.at(at) = entries[at];
    }

    return list;
}

// One alliance holding the given teams.
Standings one_alliance(std::vector<std::int32_t> teams) {
    Standings panel;
    panel.alliances = list_of({0});
    panel.teams[0] = list_of(std::move(teams));
    return panel;
}

TeamPanelScene scene_for() {
    TeamPanelScene scene;
    scene.line_height = LINE;
    scene.outer = 1;
    scene.border = 2;
    scene.highlight = 3;
    scene.screen_height = 400;
    scene.slide_low = 0;
    scene.slide_high = 0x10000;

    for (std::size_t team = 0; team < scene.teams.size(); ++team) {
        scene.teams[team].name = "T" + std::to_string(team + 1);
        scene.teams[team].colour_slot = static_cast<std::int32_t>(team);
        scene.teams[team].fill = 10 + static_cast<std::int32_t>(team);
        scene.teams[team].health = 0x8000;  // a 54-pixel bar
    }

    return scene;
}

std::vector<ScreenImage> run(const Standings& panel, const TeamPanelScene& scene, FakePictures& pictures,
                             std::array<TeamBarState, 6>& bars) {
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_team_panel(panel, scene, bars, pictures, list).has_value());
    std::vector<ScreenImage> images;

    for (const auto& record : list.records()) {
        images.push_back(std::get<ScreenImage>(record));
    }

    return images;
}

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

}  // namespace

TEST_CASE("a team draws its name left of its bar, centred on its line", "[hud][team-panel]") {
    FakePictures pictures;
    std::array<TeamBarState, 6> bars{};
    const Standings panel = one_alliance({2});
    const std::vector<ScreenImage> images = run(panel, scene_for(), pictures, bars);
    REQUIRE(images.size() == 2);
    // The panel's top: 201 pixels down less the slide (0) times 12.
    const Fixed y = px(201 + (LINE / 2));
    CHECK(images[0] == ScreenImage{.key = SortKey{256},
                                   .x = px(8 - ((10 + 24) / 2)),
                                   .y = y,
                                   .image = ImageId{102},
                                   .source_top = 0,
                                   .source_right = 10,
                                   .source_bottom = 9,
                                   .blit_flags = 0});
    CHECK(images[1] == ScreenImage{.key = SortKey{256},
                                   .x = px(8 + ((54 + 4) / 2)),
                                   .y = y,
                                   .image = ImageId{202},
                                   .source_top = 0,
                                   .source_right = 54,
                                   .source_bottom = LINE + 1,
                                   .blit_flags = 0});
    CHECK(pictures.names[0].slot == 1);
    CHECK(bars[1].width == 54);
    // The frame: outer around, border inset, fill inside, corners 0.
    const auto& bar = pictures.bar(2);
    CHECK(bar.at(0, 0) == 0);
    CHECK(bar.at(1, 0) == 2);
    CHECK(bar.at(1, 1) == 2);
    CHECK(bar.at(2, 2) == 1);
    CHECK(bar.at(3, 3) == 11);
}

TEST_CASE("the active team blinks every 25 frames in the highlight", "[hud][team-panel]") {
    FakePictures pictures;
    std::array<TeamBarState, 6> bars{};
    TeamPanelScene scene = scene_for();
    scene.teams[0].active = true;
    scene.frame = 25;
    static_cast<void>(run(one_alliance({1}), scene, pictures, bars));
    CHECK(pictures.names.back().slot == 6);
    CHECK(bars[0].highlight == 1);
    CHECK(pictures.bar(1).at(3, 3) == 3);
    // The same width and blink keep the bar as it is.
    pictures.bar(1).put_pixel(3, 3, 77);
    static_cast<void>(run(one_alliance({1}), scene, pictures, bars));
    CHECK(pictures.bar(1).at(3, 3) == 77);
    scene.frame = 50;
    static_cast<void>(run(one_alliance({1}), scene, pictures, bars));
    CHECK(pictures.names.back().slot == 0);
    CHECK(pictures.bar(1).at(3, 3) == 10);
}

TEST_CASE("a hidden name hides its flag too; names can be switched off", "[hud][team-panel]") {
    FakePictures pictures;
    std::array<TeamBarState, 6> bars{};
    TeamPanelScene scene = scene_for();
    scene.teams[0].flag = ImageId{55};
    std::vector<ScreenImage> images = run(one_alliance({1}), scene, pictures, bars);
    REQUIRE(images.size() == 3);
    CHECK(images[1].x == px(8 + ((54 + 20 + 4) / 2)));  // the bar past the flag
    CHECK(images[2] == ScreenImage{.key = SortKey{256},
                                   .x = px(8),
                                   .y = images[0].y,
                                   .image = ImageId{55},
                                   .source_top = 0,
                                   .source_right = 20,
                                   .source_bottom = 17,
                                   .blit_flags = 0});
    scene.teams[0].name_hidden = true;
    CHECK(run(one_alliance({1}), scene, pictures, bars).size() == 1);
    scene.teams[0].name_hidden = false;
    scene.names_shown = false;
    CHECK(run(one_alliance({1}), scene, pictures, bars).size() == 2);  // the bar and the flag
}

TEST_CASE("a long bar goes in 128-pixel strips, each row by row", "[hud][team-panel]") {
    FakePictures pictures;
    std::array<TeamBarState, 6> bars{};
    TeamPanelScene scene = scene_for();
    scene.teams[0].health = 0x40000;  // 404 pixels: four strips
    std::vector<ScreenImage> images = run(one_alliance({1}), scene, pictures, bars);
    REQUIRE(images.size() == 5);
    CHECK(images[1].source_right == 128);
    CHECK(images[4].source_right == 20);
    CHECK(images[2].source_top == 1);
    CHECK(images[2].x.raw() == (8 << 16) + ((128 + 256 + 4) << 16) / 2);
    CHECK(images[3].y.raw() == images[1].y.raw() - 0x10000);
    // No more strips than the bar's rows; none for an empty bar.
    scene.line_height = 1;
    FakePictures low;
    images = run(one_alliance({1}), scene, low, bars);
    CHECK(images.size() == 3);
    scene.teams[0].health = -0x20000;
    FakePictures empty;
    CHECK(run(one_alliance({1}), scene, empty, bars).size() == 1);
}

TEST_CASE("a burning bar takes its flames from the first or second picture", "[hud][team-panel]") {
    FakePictures pictures;
    std::array<TeamBarState, 6> bars{};
    TeamPanelScene scene = scene_for();
    scene.teams[0].flame = 1;
    scene.teams[1].flame = 2;
    static_cast<void>(run(one_alliance({1, 2}), scene, pictures, bars));
    CHECK(pictures.asked_flames == std::vector<std::int32_t>{1, 0});
    CHECK(pictures.bar(1).at(3, 3) == 33);
    CHECK(pictures.bar(1).at(2, 2) == 1);
    pictures.has_flames = false;
    pictures.bar(1).put_pixel(3, 3, 0);
    static_cast<void>(run(one_alliance({1}), scene, pictures, bars));
    CHECK(pictures.bar(1).at(3, 3) == 0);
    // Flames whose rows end before the bar's are refused.
    FakePictures short_flames;
    short_flames.flame_rows = 2;
    short_flames.flame_pixels.resize(std::size_t{120} * 2);
    wh::renderer::DrawList list;
    CHECK(wh::renderer::match_view::draw_team_panel(one_alliance({1}), scene, bars, short_flames, list) ==
          std::unexpected(TeamPanelError::FLAMES_OUTSIDE));
}

TEST_CASE("alliances stack with a 3-pixel gap and each team takes the next key", "[hud][team-panel]") {
    FakePictures pictures;
    std::array<TeamBarState, 6> bars{};
    Standings panel;
    panel.alliances = list_of({0, 1});
    panel.teams[0] = list_of({1, 3});
    panel.teams[1] = list_of({2});
    TeamPanelScene scene = scene_for();
    scene.slide = 0x20000;  // kept to the highest slide, 1.0
    const std::vector<ScreenImage> images = run(panel, scene, pictures, bars);
    REQUIRE(images.size() == 6);
    // The panel is 2 * 8 + 3 + 8 + 3 = 30 pixels: its top 201 - 31.
    CHECK(images[0].y == px(170 + 4));
    CHECK(images[2].y == px(170 + 8 + 4));
    CHECK(images[4].y == px(170 + 16 + 3 + 4));
    CHECK(images[4].key == SortKey{254});
    scene.slide = -5;  // kept to the lowest, 0
    const std::vector<ScreenImage> low = run(panel, scene, pictures, bars);
    CHECK(low[0].y == px(201 + 4));
}

TEST_CASE("two teams swapping slide past each other on a sine", "[hud][team-panel]") {
    std::array<TeamBarState, 6> bars{};
    const auto positions = [&](std::int32_t swap_index, std::int32_t progress) {
        Standings panel = one_alliance({1, 2, 3});
        panel.teams[0].swap_index = swap_index;
        panel.teams[0].swap_progress = progress;
        FakePictures pictures;
        TeamPanelScene scene = scene_for();
        scene.names_shown = false;
        const std::vector<ScreenImage> images = run(panel, scene, pictures, bars);
        std::vector<std::pair<std::int32_t, std::int32_t>> placed;
        placed.reserve(images.size());

        for (const ScreenImage& image : images) {
            placed.emplace_back(image.x.whole(), image.y.whole());
        }

        return placed;
    };
    const auto still = positions(-1, 0);
    // Half way: the upper one down by half a line and out to the right, the
    // lower one up and out to the left; on an odd swap the other way round.
    const auto even = positions(0, 0x8000);
    CHECK(even[0].second == still[0].second + 4);
    CHECK(even[1].second == still[1].second - 4);
    CHECK(even[0].first > still[0].first);
    CHECK(even[1].first < still[1].first);
    CHECK(even[2] == still[2]);
    const auto odd = positions(1, 0x8000);
    CHECK(odd[1].first < still[1].first);
    CHECK(odd[2].first > still[2].first);
}

TEST_CASE("a falling team drops by its share of the panel; a bouncing one is not drawn", "[hud][team-panel]") {
    std::array<TeamBarState, 6> bars{};
    Standings panel = one_alliance({1, 2});
    panel.teams[0].drop_state = wh::sim::DropState::FALLING;
    panel.teams[0].drop_index = 1;
    panel.teams[0].drop_progress = 0x8000;
    TeamPanelScene scene = scene_for();
    scene.names_shown = false;
    FakePictures falling;
    std::vector<ScreenImage> images = run(panel, scene, falling, bars);
    REQUIRE(images.size() == 2);
    // Half (16.16) times the height left after the first team: the group's
    // 19 pixels (with its gap) less 8, 5.5 pixels, kept as 5.
    CHECK(images[1].y.raw() - images[0].y.raw() == (LINE + 5) << 16);
    panel.teams[0].drop_state = wh::sim::DropState::BOUNCING;
    panel.teams[0].drop_progress = 0x8000;
    FakePictures bouncing;
    images = run(panel, scene, bouncing, bars);
    REQUIRE(images.size() == 1);
    // The list's own drop (half the bouncing team's 8 pixels) moves it down.
    CHECK(images[0].y == px(201 + 4 + (LINE / 2)));
    // A group bouncing in the alliances moves the groups below it.
    Standings nested;
    nested.alliances = list_of({0, 1});
    nested.teams[0] = list_of({1, 2});
    nested.teams[0].drop_state = wh::sim::DropState::BOUNCING;
    nested.teams[0].drop_index = 0;
    nested.teams[0].drop_progress = 0x10000;
    nested.teams[1] = list_of({3});
    FakePictures groups;
    images = run(nested, scene, groups, bars);
    REQUIRE(images.size() == 2);
}

TEST_CASE("a name the fonts refuse stops the panel", "[hud][team-panel]") {
    std::array<TeamBarState, 6> bars{};

    for (const auto& [error, expected] :
         {std::pair{TextImageError::NO_FONT, TeamPanelError::NAME_NO_FONT},
          std::pair{TextImageError::FONT_SLOT_OUT_OF_TABLE, TeamPanelError::NAME_FONT_OUT_OF_TABLE}}) {
        FakePictures pictures;
        pictures.fail = error;
        wh::renderer::DrawList list;
        CHECK(wh::renderer::match_view::draw_team_panel(one_alliance({1, 2}), scene_for(), bars, pictures, list) ==
              std::unexpected(expected));
    }

    // In a group under the alliances too.
    Standings nested;
    nested.alliances = list_of({0});
    nested.teams[0] = list_of({4});
    FakePictures pictures;
    pictures.fail = TextImageError::NO_FONT;
    wh::renderer::DrawList list;
    CHECK(!wh::renderer::match_view::draw_team_panel(nested, scene_for(), bars, pictures, list).has_value());
}
