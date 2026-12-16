// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's weapon icon: its box grows over the worm and sways
// its way.
#include <wh/renderer/match_view/worms/weapon_icon.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::SortKey;
using wh::renderer::WorldImage;
using wh::renderer::match_view::IconBoxSize;
using wh::renderer::match_view::IconBoxState;

namespace {

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

// A 32 by 32 icon, each pixel its column.
struct Icon {
    Icon() : pixels(std::size_t{32} * 32) {
        for (std::size_t at = 0; at < pixels.size(); ++at) {
            pixels[at] = static_cast<std::uint8_t>(at % 32);
        }
    }

    [[nodiscard]] wh::renderer::ImageView view() const {
        return {.width = 32, .height = 32, .stride = 32, .pixels = pixels};
    }

    std::vector<std::uint8_t> pixels;
};

}  // namespace

TEST_CASE("the icon's box grows to its full size, bordered", "[worms][icon]") {
    const Icon icon;
    wh::renderer::IndexedSurface box(30, 30);
    IconBoxState state;
    REQUIRE(wh::renderer::match_view::draw_icon_box(box, state, icon.view(), 1, 0x20000, 4, 2) == IconBoxSize{30, 30});
    CHECK(state.width == 28);
    CHECK(box.at(0, 0) == 0);
    CHECK(box.at(1, 0) == 4);
    CHECK(box.at(0, 1) == 4);
    CHECK(box.at(29, 29) == 0);
    CHECK(box.at(1, 1) == 2);   // the icon's column 2
    CHECK(box.at(28, 1) == 29);
    // Half grown: 14 inside, the icon's middle.
    REQUIRE(wh::renderer::match_view::draw_icon_box(box, state, icon.view(), 1, 0x8000, 4, 2) == IconBoxSize{16, 16});
    CHECK(box.at(1, 1) == 9);
    CHECK(box.at(15, 1) == 4);
    // Nothing grown is the frame alone; a negative growth is none.
    REQUIRE(wh::renderer::match_view::draw_icon_box(box, state, icon.view(), 1, -5, 4, 2) == IconBoxSize{2, 2});
    // The box's check holds only for what it never records.
    state = {.width = 14, .height = 14, .border = 4, .inside = 2, .icon = 1};
    box.put_pixel(1, 1, 99);
    REQUIRE(wh::renderer::match_view::draw_icon_box(box, state, icon.view(), 1, 0x8000, 4, 2) == IconBoxSize{16, 16});
    CHECK(box.at(1, 1) == 99);

    for (const auto& changed : {IconBoxState{.width = 14, .height = 14, .border = 4, .inside = 2, .icon = 2},
                                IconBoxState{.width = 14, .height = 14, .border = 4, .inside = 3, .icon = 1},
                                IconBoxState{.width = 14, .height = 14, .border = 5, .inside = 2, .icon = 1},
                                IconBoxState{.width = 14, .height = 12, .border = 4, .inside = 2, .icon = 1}}) {
        state = changed;
        box.put_pixel(1, 1, 99);
        REQUIRE(wh::renderer::match_view::draw_icon_box(box, state, icon.view(), 1, 0x8000, 4, 2) ==
                IconBoxSize{16, 16});
        CHECK(box.at(1, 1) == 9);
    }

    const std::vector<std::uint8_t> short_pixels(10, 1);
    const wh::renderer::ImageView cut{.width = 32, .height = 32, .stride = 32, .pixels = short_pixels};
    CHECK(wh::renderer::match_view::draw_icon_box(box, state, cut, 3, 0x10000, 4, 2) ==
          std::unexpected(wh::renderer::BlitFault::SOURCE_OUTSIDE));
}

TEST_CASE("the weapon icon rises over the worm while it pops", "[worms][icon]") {
    const Icon icon;
    wh::renderer::IndexedSurface box(30, 30);
    IconBoxState state;
    wh::renderer::match_view::WeaponIconScene worm{.x = px(100),
                                                   .y = px(100),
                                                   .handle = 2,
                                                   .active = true,
                                                   .icon = icon.view(),
                                                   .icon_key = 1,
                                                   .popped = 0x10000,
                                                   .popped_target = 0x10000,
                                                   .sway = 0x10000,
                                                   .facing = 1,
                                                   .between_steps = 0x8000,
                                                   .frame_count = 25,
                                                   .border = 4,
                                                   .highlight = 5,
                                                   .inside = 2,
                                                   .box_image = ImageId{9}};
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_weapon_icon(worm, box, state, list).has_value());
    REQUIRE(list.records().size() == 1);
    CHECK(list.readable()[0] == 1);
    CHECK(std::get<WorldImage>(list.records()[0]) == WorldImage{.key = SortKey{0xD0107},
                                                                .x = px(120),
                                                                .y = px(72),
                                                                .image = ImageId{9},
                                                                .source_right = 30,
                                                                .source_bottom = 30,
                                                                .blit_flags = 0});
    CHECK(box.at(1, 0) == 4);
    worm.frame_count = 0;
    worm.popped = 0x8000;  // easing a tenth (at least 0.1) toward 1.0, half a step on
    worm.sway = 0;
    REQUIRE(wh::renderer::match_view::draw_weapon_icon(worm, box, state, list).has_value());
    CHECK(box.at(1, 0) == 5);
    CHECK(std::get<WorldImage>(list.records()[1]).source_right == 16);

    worm.popped = 0;
    REQUIRE(wh::renderer::match_view::draw_weapon_icon(worm, box, state, list).has_value());
    worm.popped = 0x10000;
    worm.active = false;
    REQUIRE(wh::renderer::match_view::draw_weapon_icon(worm, box, state, list).has_value());
    worm.active = true;
    worm.icon.reset();
    REQUIRE(wh::renderer::match_view::draw_weapon_icon(worm, box, state, list).has_value());
    CHECK(list.records().size() == 2);

    const std::vector<std::uint8_t> short_pixels(10, 1);
    worm.icon = wh::renderer::ImageView{.width = 32, .height = 32, .stride = 32, .pixels = short_pixels};
    worm.icon_key = 7;
    CHECK(wh::renderer::match_view::draw_weapon_icon(worm, box, state, list) ==
          std::unexpected(wh::renderer::BlitFault::SOURCE_OUTSIDE));
}
