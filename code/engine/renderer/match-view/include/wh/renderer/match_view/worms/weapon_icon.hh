// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's weapon icon: the icon of the weapon a worm picks
// pops up in a box over it, growing toward its full size and swaying to the
// side it faces.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <cstdint>
#include <expected>
#include <optional>

namespace wh::renderer::match_view {

// The worm's icon box as the game keeps it.
struct IconBoxState {
    std::int32_t width = -1;      // the last box's inside
    std::int32_t height = -1;
    std::int32_t border = -1;     // what a redraw is checked against, never written
    std::int32_t inside = -1;
    std::int32_t source_x = 2;
    std::int32_t source_y = 2;
    std::int32_t full_width = 28;
    std::int32_t full_height = 28;
    std::uintptr_t icon = 0;      // likewise never written
};

struct IconBoxSize {
    std::int32_t width = 0;
    std::int32_t height = 0;

    friend constexpr bool operator==(const IconBoxSize&, const IconBoxSize&) = default;
};

// The box `grown` (16.16, clamped to 0..1.0) of its full size, a 1-pixel border
// with its corners cleared and the icon's middle inside. `icon_key` names the
// icon for the box's check.
[[nodiscard]] std::expected<IconBoxSize, renderer::BlitFault> draw_icon_box(renderer::IndexedSurface& box,
                                                                            IconBoxState& state,
                                                                            const renderer::ImageView& icon,
                                                                            std::uintptr_t icon_key, std::int32_t grown,
                                                                            std::int32_t border, std::int32_t inside);

struct WeaponIconScene {
    math::Fixed x{};
    math::Fixed y{};
    std::int32_t handle = 0;      // draw_handle() of the worm's handle
    bool active = false;
    std::optional<renderer::ImageView> icon{};  // none when no weapon is shown
    std::uintptr_t icon_key = 0;  // the icon's identity, for the box's check
    std::int32_t popped = 0;      // 16.16: 0 hidden
    std::int32_t popped_target = 0;
    std::int32_t sway = 0;        // 16.16
    std::int32_t facing = 0;      // sway eases toward it
    std::int32_t between_steps = 0;
    std::int32_t frame_count = 0;    // the border blinks every 25
    std::int32_t border = 0;
    std::int32_t highlight = 0;
    std::int32_t inside = 0;
    renderer::ImageId box_image{};  // the box's picture
};

// The icon's place: 20 pixels a unit of growth above the worm, less 8, and over
// to its sway.
[[nodiscard]] std::expected<void, renderer::BlitFault> draw_weapon_icon(const WeaponIconScene& worm,
                                                                        renderer::IndexedSurface& box,
                                                                        IconBoxState& state, renderer::DrawList& list);

}  // namespace wh::renderer::match_view
