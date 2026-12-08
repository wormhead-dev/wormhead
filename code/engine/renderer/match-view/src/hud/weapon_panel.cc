// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/weapon_panel.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_sub;

constexpr std::int32_t PANEL_KEY = 2;
constexpr std::int32_t POINTER_KEY = 1;
constexpr std::int32_t SLIDE_MARGIN = 30;
constexpr std::int32_t PANEL_LEFT_INSET = 12;
constexpr std::int32_t PANEL_RAISE = 24;
constexpr std::int32_t CURSOR_GAP = 2;
constexpr std::int32_t CURSOR_RAISE = 14;
constexpr std::int32_t CURSOR_PHASE = 0xA000;
constexpr std::uint32_t TEAM_CURSORS = 0x20;
constexpr std::uint32_t FIRST_POINTER = 0x8000025;
constexpr std::uint32_t SECOND_POINTER = 0x10000020;

// A 16.16 product: bits 16..47 of the signed product.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

std::int32_t whole(std::int32_t pixels) { return Fixed::from_int(pixels).raw(); }

void pointer(renderer::DrawList& list, std::int32_t x, std::int32_t y, std::uint32_t sprite) {
    static_cast<void>(list.push(renderer::ScreenSprite{.key = renderer::SortKey{POINTER_KEY},
                                                       .x = Fixed::from_raw(x),
                                                       .y = Fixed::from_raw(y),
                                                       .sprite = sprite,
                                                       .phase = CURSOR_PHASE}));
}

}  // namespace

void draw_weapon_panel(const WeaponPanelScene& panel, renderer::DrawList& list) {
    if (panel.slide == 0) {
        return;
    }

    const std::int32_t half_width = panel.screen_width / 2;
    const std::int32_t half_height = panel.screen_height / 2;
    // Still to slide: the panel's width and 30 more, by the share not yet in.
    const std::int32_t still_out =
        scaled(whole(wrapping_add(panel.width, SLIDE_MARGIN)), wrapping_sub(Fixed::ONE_RAW, panel.slide));
    const std::int32_t y =
        whole(wrapping_sub(wrapping_sub(half_height, wrapping_sub(panel.height, 1) / 2), PANEL_RAISE));
    const std::int32_t x = wrapping_add(
        whole(wrapping_sub(wrapping_sub(half_width, wrapping_sub(panel.width, 1) / 2), PANEL_LEFT_INSET)), still_out);
    static_cast<void>(list.push(renderer::ScreenImage{.key = renderer::SortKey{PANEL_KEY},
                                                      .x = Fixed::from_raw(x),
                                                      .y = Fixed::from_raw(y),
                                                      .image = panel.image,
                                                      .source_top = 0,
                                                      .source_right = panel.width,
                                                      .source_bottom = panel.height,
                                                      .blit_flags = 0}));

    if (panel.place < 0 || panel.pointer_stack.empty() || panel.pointer_stack.front() != panel.place) {
        return;
    }

    const std::int32_t cursor_x =
        wrapping_add(wrapping_add(still_out, whole(wrapping_sub(wrapping_sub(half_width, panel.width), CURSOR_GAP))),
                     panel.cursor_x);
    const std::int32_t cursor_y =
        wrapping_add(whole(wrapping_sub(wrapping_sub(half_height, panel.height), CURSOR_RAISE)), panel.cursor_y);

    if (!panel.cursor_shown) {
        return;
    }

    if (panel.team != 0) {
        pointer(list, cursor_x, cursor_y, panel.team_slot + TEAM_CURSORS);
        return;
    }

    pointer(list, cursor_x, cursor_y, FIRST_POINTER);
    pointer(list, cursor_x, cursor_y, SECOND_POINTER);
}

}  // namespace wh::renderer::match_view
