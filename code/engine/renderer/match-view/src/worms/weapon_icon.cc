// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/worms/weapon_icon.hh>

#include <easing/approach.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/raster/clipped.hh>

#include <algorithm>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

// A value eased toward its target, then taken that far between steps.
std::int32_t between(std::int32_t value, std::int32_t target, std::int32_t minimum_step, std::int32_t fraction) {
    const std::int32_t eased = approach(Fixed::from_raw(value), Fixed::from_raw(target), minimum_step).raw();
    return wrapping_add(value, scaled(fraction, wrapping_sub(eased, value)));
}

}  // namespace

std::expected<IconBoxSize, renderer::BlitFault> draw_icon_box(renderer::IndexedSurface& box, IconBoxState& state,
                                                              const renderer::ImageView& icon, std::uintptr_t icon_key,
                                                              std::int32_t grown, std::int32_t border,
                                                              std::int32_t inside) {
    constexpr std::uint32_t EVEN = 0xFFFFFFFE;
    constexpr std::int32_t FRAME = 2;
    const std::int32_t size = std::clamp(grown, 0, Fixed::ONE_RAW);
    const auto width = static_cast<std::int32_t>(static_cast<std::uint32_t>(scaled(size, state.full_width)) & EVEN);
    const auto height = static_cast<std::int32_t>(static_cast<std::uint32_t>(scaled(size, state.full_height)) & EVEN);
    if (width == state.width && height == state.height && icon_key == state.icon && inside == state.inside &&
        border == state.border) {
        return IconBoxSize{.width = state.width + FRAME, .height = state.height + FRAME};
    }

    state.height = height;
    state.width = width;
    const std::int32_t outer_width = width + FRAME;
    const std::int32_t outer_height = height + FRAME;
    const std::int32_t right = outer_width - 1;
    const std::int32_t bottom = outer_height - 1;
    renderer::fill_rect_clipped(box, 0, 0, outer_width, outer_height, inside);
    renderer::fill_row_clipped(box, 1, right, 0, border);
    renderer::fill_column_clipped(box, 0, 1, bottom, border);
    renderer::fill_column_clipped(box, right, 1, bottom, border);
    renderer::fill_row_clipped(box, 1, right, bottom, border);
    box.put_pixel(0, 0, 0);
    box.put_pixel(right, 0, 0);
    box.put_pixel(0, bottom, 0);
    box.put_pixel(right, bottom, 0);
    // The icon's middle, as wide as the box is inside and as tall.
    const auto copied =
        renderer::blit_rect(box, {.x = 1,
                                  .y = 1,
                                  .width = width,
                                  .height = width,
                                  .source = icon,
                                  .source_x = state.source_x + ((state.full_width - outer_width + FRAME) / 2),
                                  .source_y = state.source_y + ((state.full_height - outer_height + FRAME) / 2)});
    if (!copied) {
        return std::unexpected(copied.error());
    }

    return IconBoxSize{.width = outer_width, .height = outer_height};
}

std::expected<void, renderer::BlitFault> draw_weapon_icon(const WeaponIconScene& worm, renderer::IndexedSurface& box,
                                                          IconBoxState& state, renderer::DrawList& list) {
    constexpr std::int32_t SWAY_STEP = 655;
    constexpr std::int32_t POP_STEP = 6553;
    constexpr std::int32_t RISE = 20;
    constexpr std::int32_t ABOVE = 0x80000;
    constexpr std::int32_t FIRST_KEY = 0xD00FF;
    constexpr std::int32_t KEY_SPACING = 4;
    constexpr std::int32_t BLINK_FRAMES = 25;

    if (worm.popped == 0 || !worm.icon || !worm.active) {
        return {};
    }

    const std::int32_t sway = between(worm.sway, Fixed::from_int(worm.facing).raw(), SWAY_STEP, worm.between_steps);
    const std::int32_t grown = between(worm.popped, worm.popped_target, POP_STEP, worm.between_steps);
    const std::int32_t border = ((worm.frame_count / BLINK_FRAMES) & 1) != 0 ? worm.border : worm.highlight;
    const auto size = draw_icon_box(box, state, *worm.icon, worm.icon_key, grown, border, worm.inside);
    if (!size) {
        return std::unexpected(size.error());
    }

    const std::int32_t lifted = wrapping_mul(RISE, grown);
    static_cast<void>(list.push(
        renderer::WorldImage{.key = renderer::SortKey{wrapping_add(wrapping_mul(KEY_SPACING, worm.handle), FIRST_KEY)},
                             .x = Fixed::from_raw(wrapping_add(worm.x.raw(), scaled(lifted, sway))),
                             .y = Fixed::from_raw(wrapping_sub(wrapping_sub(worm.y.raw(), lifted), ABOVE)),
                             .image = worm.box_image,
                             .source_right = size->width,
                             .source_bottom = size->height,
                             .blit_flags = 0},
        true));
    return {};
}

}  // namespace wh::renderer::match_view
