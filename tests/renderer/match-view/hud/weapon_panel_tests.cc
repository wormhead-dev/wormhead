// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's network status panel: it slides in to the screen's
// middle, with a marker beside it while its sound is the oldest playing.
#include <wh/renderer/match_view/hud/weapon_panel.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::ScreenImage;
using wh::renderer::ScreenSprite;
using wh::renderer::SortKey;
using wh::renderer::match_view::WeaponPanelScene;

namespace {

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

constexpr std::array<std::int16_t, 2> TWO_ON_TOP{2, 1};

WeaponPanelScene panel() {
    return {.slide = 0x10000,
            .width = 100,
            .height = 40,
            .image = ImageId{7},
            .screen_width = 640,
            .screen_height = 480,
            .place = 2,
            .pointer_stack = TWO_ON_TOP,
            .cursor_x = px(5).raw(),
            .cursor_y = px(3).raw(),
            .cursor_shown = true,
            .team = 3,
            .team_slot = 3};
}

std::vector<wh::renderer::Record> drawn(const WeaponPanelScene& scene) {
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_weapon_panel(scene, list);
    return {list.records().begin(), list.records().end()};
}

}  // namespace

TEST_CASE("the panel sits in the screen's middle once slid in, its pointer over it", "[hud][weapon-panel]") {
    const auto records = drawn(panel());
    REQUIRE(records.size() == 2);
    CHECK(std::get<ScreenImage>(records[0]) == ScreenImage{.key = SortKey{2},
                                                           .x = px(259),
                                                           .y = px(197),
                                                           .image = ImageId{7},
                                                           .source_top = 0,
                                                           .source_right = 100,
                                                           .source_bottom = 40,
                                                           .blit_flags = 0});
    CHECK(std::get<ScreenSprite>(records[1]) ==
          ScreenSprite{.key = SortKey{1}, .x = px(223), .y = px(189), .sprite = 0x23, .phase = 0xA000});
}

TEST_CASE("half slid in, the panel and its pointer are still out by half its width and 30", "[hud][weapon-panel]") {
    auto scene = panel();
    scene.slide = 0x8000;
    const auto records = drawn(scene);
    CHECK(std::get<ScreenImage>(records[0]).x == px(324));
    CHECK(std::get<ScreenSprite>(records[1]).x == px(288));
}

TEST_CASE("a panel not slid in at all is not drawn", "[hud][weapon-panel]") {
    auto scene = panel();
    scene.slide = 0;
    CHECK(drawn(scene).empty());
}

TEST_CASE("without a team the panel shows the two plain pointer sprites", "[hud][weapon-panel]") {
    auto scene = panel();
    scene.team = 0;
    const auto records = drawn(scene);
    REQUIRE(records.size() == 3);
    CHECK(std::get<ScreenSprite>(records[1]).sprite == 0x8000025);
    CHECK(std::get<ScreenSprite>(records[2]).sprite == 0x10000020);
}

TEST_CASE("the pointer is left off unless the panel's place tops the stack and it is open", "[hud][weapon-panel]") {
    constexpr std::array<std::int16_t, 2> ONE_ON_TOP{1, 2};
    auto second = panel();
    second.pointer_stack = ONE_ON_TOP;
    CHECK(drawn(second).size() == 1);
    auto none = panel();
    none.place = -1;
    CHECK(drawn(none).size() == 1);
    auto empty = panel();
    empty.pointer_stack = {};
    CHECK(drawn(empty).size() == 1);
    auto hidden = panel();
    hidden.cursor_shown = false;
    CHECK(drawn(hidden).size() == 1);
}
