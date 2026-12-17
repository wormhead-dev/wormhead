// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/effects/score_popup.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_sub;

constexpr std::uint32_t LOW_WORD = 0xFFFF;
constexpr std::int32_t JITTER_CENTRE = 0x8000;
constexpr std::int32_t DAMPING = 0xCCCC;  // 0.8
constexpr std::int32_t OPAQUE = 0x10000;

std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

}  // namespace

std::optional<ScorePopup> score_popup(const sim::DamageFigureRises& figure, bool large_text, std::uint32_t picture) {
    if (figure.colour < 0 || figure.colour >= static_cast<std::int32_t>(TEXT_SLOTS)) {
        return std::nullopt;
    }

    const std::size_t style = large_text ? 2 : 1;
    const auto font =
        static_cast<std::size_t>(TEXT_FONTS.at((style * TEXT_SLOTS) + static_cast<std::size_t>(figure.colour)));
    const auto end = std::ranges::find(figure.text, '\0');
    return ScorePopup{.text = std::string(figure.text.begin(), end),
                      .x = figure.x,
                      .y = figure.y,
                      .speed_x = {},
                      .speed_y = {},
                      .slot = FONT_SLOTS.at(font),
                      .handle = figure.handle,
                      .face = FONT_FACES.at(font),
                      .picture = picture};
}

// The popup's message PRESENTATION.
bool step_score_popup(ScorePopup& popup, std::int32_t water_line, std::uint32_t& random) {
    constexpr std::int32_t LIFT = 0x5C28;
    constexpr std::uint32_t MULTIPLIER = 1664525;
    constexpr std::uint32_t INCREMENT = 1013904223;
    popup.x += popup.speed_x;
    popup.y += popup.speed_y;
    const std::int32_t speed_y = wrapping_sub(popup.speed_y.raw(), LIFT);
    random = (random * MULTIPLIER) + INCREMENT;
    const auto high = static_cast<std::int32_t>(random >> Fixed::WHOLE_SHIFT);
    const auto low = static_cast<std::int32_t>(random & LOW_WORD);
    popup.speed_x =
        Fixed::from_raw(scaled(DAMPING, wrapping_sub(wrapping_add(high, popup.speed_x.raw()), JITTER_CENTRE)));
    popup.speed_y = Fixed::from_raw(scaled(DAMPING, wrapping_sub(wrapping_add(low, speed_y), JITTER_CENTRE)));
    // The y's high word, read signed.
    return static_cast<std::int16_t>(popup.y.whole()) > water_line;
}

// The popup's message RENDER.
std::expected<void, TextImageError> draw_score_popup(const ScorePopup& popup, std::int32_t between_steps,
                                                     std::int32_t water_line, std::int32_t background,
                                                     std::int32_t border, PopupPicture& picture,
                                                     renderer::DrawList& list) {
    constexpr std::int32_t FIRST_KEY = 0x150001;
    const std::int32_t x = wrapping_add(scaled(popup.speed_x.raw(), between_steps), popup.x.raw());
    const std::int32_t y = wrapping_add(scaled(popup.speed_y.raw(), between_steps), popup.y.raw());
    if ((y >> Fixed::WHOLE_SHIFT) <= water_line) {
        return {};
    }

    const auto drawn = picture.render(
        {.text = popup.text, .slot = popup.slot, .background = background, .border = border, .alpha = OPAQUE});
    if (!drawn) {
        return std::unexpected(drawn.error());
    }

    static_cast<void>(list.push(renderer::WorldImage{.key = renderer::SortKey{wrapping_add(popup.handle, FIRST_KEY)},
                                                     .x = Fixed::from_raw(x),
                                                     .y = Fixed::from_raw(y),
                                                     .image = drawn->image,
                                                     .source_right = drawn->width,
                                                     .source_bottom = drawn->height,
                                                     .blit_flags = 0},
                                true));
    return {};
}

}  // namespace wh::renderer::match_view
