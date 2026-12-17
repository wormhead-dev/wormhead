// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/worms/worm_tags.hh>

#include <wh/math/angle.hh>
#include <wh/math/distance.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/state/rules.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <ranges>
#include <string>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_neg;
using math::wrapping_sub;

constexpr std::int32_t OPAQUE = 0x10000;

// A 16.16 product: bits 16..47 of the signed product.
std::int32_t scaled(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT);
}

std::int32_t pixels(std::int32_t whole) { return Fixed::from_int(whole).raw(); }

renderer::SortKey key(std::int32_t handle, std::int32_t layer) {
    constexpr std::int32_t PER_HANDLE = 4;
    return renderer::SortKey{wrapping_add(wrapping_mul(handle, PER_HANDLE), layer)};
}

WormDrawError error_of(TextImageError error) {
    return error == TextImageError::FONT_SLOT_OUT_OF_TABLE ? WormDrawError::TEXT_FONT_OUT_OF_TABLE
                                                           : WormDrawError::TEXT_NO_FONT;
}

// One tag: the text drawn into its picture and its record pushed.
std::expected<void, WormDrawError> tag(WormTextPictures& texts, WormText picture, const TextRequest& request,
                                       renderer::DrawList& list, renderer::SortKey sort_key, Fixed x, std::int32_t y,
                                       std::uint32_t flags) {
    const auto drawn = texts.render(picture, request);
    if (!drawn) {
        return std::unexpected(error_of(drawn.error()));
    }

    list.push(renderer::WorldImage{.key = sort_key,
                                   .x = x,
                                   .y = Fixed::from_raw(y),
                                   .image = drawn->image,
                                   .source_right = drawn->width,
                                   .source_bottom = drawn->height,
                                   .blit_flags = flags},
              true);
    return {};
}

// The tags' height, easing toward its target between steps by a twentieth
// of the gap, at least 0x20C (as the turn arrow's).
std::int32_t eased_factor(std::int32_t factor, std::int32_t target, std::int32_t between_steps) {
    constexpr std::int32_t EASE = 0xCCC;
    constexpr std::int32_t LEAST_STEP = 0x20C;
    const std::int32_t gap = wrapping_sub(target, factor);
    std::int32_t step = scaled(gap, EASE);
    if (wrapping_abs(gap) <= LEAST_STEP) {
        step = gap;
    } else if (wrapping_abs(step) < LEAST_STEP) {
        step = step >= 0 ? LEAST_STEP : -LEAST_STEP;
    }

    return wrapping_add(factor, scaled(step, between_steps));
}

}  // namespace

std::expected<TextResult, TextImageError> WormTextImages::render(WormText text, const TextRequest& request) {
    static constexpr std::array<TextImage WormTexts::*, 5> PICTURES{
        &WormTexts::name, &WormTexts::team, &WormTexts::jet_pack, &WormTexts::health, &WormTexts::popup};
    return ((*texts_).*PICTURES.at(static_cast<std::size_t>(text))).render(request, *driver_);
}

// A number in decimal.
std::string decimal(std::int32_t value) {
    constexpr std::int32_t BASE = 10;
    const bool negative = value < 0;
    if (negative) {
        value = wrapping_neg(value);
    }

    std::string digits;

    do {
        digits.push_back(static_cast<char>('0' + (value % BASE)));
        value /= BASE;
    } while (value != 0);

    if (negative) {
        digits.push_back('-');
    }

    std::ranges::reverse(digits);
    return digits;
}

// The tags over the worm.
std::expected<void, WormDrawError> draw_tags(const WormScene& worm, WormTextPictures& texts, renderer::DrawList& list) {
    constexpr std::int32_t NARROW_ROWS = 17;  // the game's narrow row spacing
    constexpr std::int32_t WIDE_ROWS = 25;
    constexpr std::int32_t HIDDEN_SLOT = 7;
    constexpr std::int32_t BLINKING_SLOT = 6;
    constexpr std::int32_t BLINK_FRAMES = 25;
    constexpr std::uint32_t SEE_THROUGH = 0x4000000;  // through the second blend table
    constexpr std::int32_t NEAR_LAYER = 0xD0100;
    constexpr std::int32_t NAMES_LAYER = 0xD0101;
    constexpr std::int32_t TAG_DROP = 0x190000;      // 25 px
    constexpr std::int32_t PASSIVE_DROP = 0x280000;  // 40 px
    constexpr std::int32_t BASE_HEIGHT = 0x1800000;
    constexpr std::int32_t NAME_GAP = 25;
    constexpr std::int32_t COMPACT_TEAM_GAP = 24;
    constexpr std::int32_t TEAM_GAP = 12;
    // How many tags the match leaves off: the team's name from 1, the name from
    // 2, the health from 3.
    constexpr std::int32_t TEAM_TAG_BELOW = 1;
    constexpr std::int32_t NAME_TAG_BELOW = 2;
    constexpr std::int32_t HEALTH_TAG_BELOW = 3;

    std::int32_t slot = worm.team_colour;
    const std::int32_t row_step = worm.wide_tag_rows ? WIDE_ROWS : NARROW_ROWS;

    if (worm.names_hidden == 1) {
        slot = HIDDEN_SLOT;
    }

    const std::uint32_t flags = worm.tags_see_through ? SEE_THROUGH : 0;
    const bool blink = ((worm.frame_count / BLINK_FRAMES) & 1) != 0;
    if (worm.has_turn && !worm.turn_ending && blink) {
        slot = BLINKING_SLOT;
    }

    const std::int32_t border = worm.poisoned && blink ? worm.sick_border : worm.tag_border;
    const auto request = [&](std::string_view text) {
        return TextRequest{
            .text = text, .slot = slot, .background = worm.tag_background, .border = border, .alpha = OPAQUE};
    };
    std::int32_t y = worm.y.raw();

    const bool fuel_allowed =
        (sim::Rules{worm.logic_version}.fuel_shown_without_turn() && !worm.has_turn) || !worm.charge_held;
    if (worm.state == sim::WormState::JET_PACK && fuel_allowed && worm.jet_pack_fuel != 0) {
        const std::string fuel = decimal(worm.jet_pack_fuel >> Fixed::WHOLE_SHIFT);
        if (const auto drawn = tag(texts, WormText::JET_PACK, request(fuel), list, key(worm.handle, NEAR_LAYER), worm.x,
                                   wrapping_sub(y, TAG_DROP), flags);
            !drawn) {
            return drawn;
        }

        if (worm.tag_target == OPAQUE) {
            y = wrapping_sub(y, pixels(row_step));
        }
    }

    if (worm.tag_factor == 0) {
        return {};
    }

    const std::int32_t factor = eased_factor(worm.tag_factor, worm.tag_target, worm.between_steps);
    const std::int32_t tags_y = wrapping_sub(scaled(wrapping_add(y, BASE_HEIGHT), factor), BASE_HEIGHT);

    if (!worm.team_names_hidden && !worm.team_passive) {
        const std::string_view hidden = "?";
        const std::string_view name = worm.names_hidden > 0 ? hidden : worm.name;
        const std::string_view team = worm.names_hidden > 0 ? hidden : worm.team_name;

        if (worm.tags_left_off < NAME_TAG_BELOW) {
            const std::int32_t name_y =
                worm.compact_tags ? wrapping_sub(tags_y, TAG_DROP) : wrapping_sub(tags_y, pixels(row_step + NAME_GAP));

            if (const auto drawn = tag(texts, WormText::NAME, request(name), list, key(worm.handle, NAMES_LAYER),
                                       worm.x, name_y, flags);
                !drawn) {
                return drawn;
            }
        }

        if (worm.tags_left_off < TEAM_TAG_BELOW) {
            const std::int32_t team_y = wrapping_sub(
                tags_y, worm.compact_tags
                            ? pixels(row_step + COMPACT_TEAM_GAP)
                            : static_cast<std::int32_t>(static_cast<std::uint32_t>(row_step + TEAM_GAP) << 17));

            if (const auto drawn = tag(texts, WormText::TEAM, request(team), list, key(worm.handle, NAMES_LAYER),
                                       worm.x, team_y, flags);
                !drawn) {
                return drawn;
            }
        }
    }

    if (worm.tags_left_off < HEALTH_TAG_BELOW && !worm.compact_tags) {
        const std::int32_t drop = worm.team_passive && !worm.team_names_hidden ? PASSIVE_DROP : TAG_DROP;
        return tag(texts, WormText::HEALTH, request(worm.health), list, key(worm.handle, NEAR_LAYER), worm.x,
                   wrapping_sub(tags_y, drop), flags);
    }

    return {};
}

// The damage figure rising from the worm.
std::expected<void, WormDrawError> draw_damage(const WormScene& worm, WormTextPictures& texts,
                                               renderer::DrawList& list) {
    constexpr std::int32_t RISE_STEP = 0x395;
    constexpr std::int32_t DOUBLE_SPEED = 0x20000;
    constexpr std::int32_t RISE_PIXELS = 55;
    constexpr std::int32_t LIFT = 0x2A0000;  // 42 px
    constexpr std::int32_t LAYER = 0xD0103;

    if (!worm.damage_showing) {
        return {};
    }

    const std::int32_t ramp =
        std::min(wrapping_add(scaled(RISE_STEP, worm.step_fraction), worm.damage_progress), OPAQUE);
    const std::int32_t rise = std::min(scaled(ramp, DOUBLE_SPEED), OPAQUE);
    const TextRequest request{.text = worm.damage,
                              .slot = worm.team_colour,
                              .background = worm.tag_background,
                              .border = worm.tag_border,
                              .alpha = OPAQUE};
    return tag(texts, WormText::POPUP, request, list, key(worm.handle, LAYER), worm.x,
               wrapping_sub(wrapping_sub(worm.y.raw(), wrapping_mul(rise, RISE_PIXELS)), LIFT), 0);
}

// The marker at the map's edge for a worm off the map.
std::expected<void, WormDrawError> draw_off_map(const WormScene& worm, WormTextPictures& texts,
                                                renderer::DrawList& list) {
    constexpr std::int32_t MARGIN = 0x100000;  // 16 px
    constexpr std::int32_t INSET = 0x300000;   // 48 px
    constexpr std::int32_t MARKER_LAYER = 0xD0001;
    constexpr std::int32_t DISTANCE_LAYER = 0xD0000;
    constexpr std::uint32_t MARKERS = 0x20;
    constexpr std::int32_t DISTANCE_SLOT = 6;
    constexpr std::int32_t TENS = 10;
    constexpr std::int32_t BEHIND = 5;  // 32 px along the flight, back
    const std::int32_t x = worm.x.raw();
    const std::int32_t y = worm.y.raw();
    if (x >= wrapping_sub(worm.map_left.raw(), MARGIN) && x <= wrapping_add(worm.map_right.raw(), MARGIN) &&
        y >= wrapping_sub(worm.map_top.raw(), MARGIN)) {
        return {};
    }

    const std::int32_t marker_x =
        std::min(std::max(x, wrapping_add(worm.map_left.raw(), INSET)), wrapping_sub(worm.map_right.raw(), INSET));
    const std::int32_t marker_y = std::max(y, wrapping_add(worm.map_top.raw(), INSET));
    const std::int32_t speed_x = worm.speed_x.raw();
    const std::int32_t speed_y = worm.speed_y.raw();
    constexpr std::int32_t HALF_TURN = 0x8000;
    const std::int32_t turned =
        speed_x != 0 || speed_y != 0
            ? HALF_TURN - math::atan2(worm.speed_x, Fixed::from_raw(wrapping_neg(speed_y))).units
            : 0;
    list.push(renderer::WorldSprite{.key = key(worm.handle, MARKER_LAYER),
                                    .x = Fixed::from_raw(marker_x),
                                    .y = Fixed::from_raw(marker_y),
                                    .sprite = static_cast<std::uint32_t>(worm.team_colour) + MARKERS,
                                    .phase = turned},
              true);

    Fixed away_x = Fixed::from_raw(wrapping_sub(x, marker_x));
    Fixed away_y = Fixed::from_raw(wrapping_sub(y, marker_y));
    const Fixed distance = math::normalize(away_x, away_y, worm.logic_version);
    const std::string text = decimal(distance.whole() / TENS);
    Fixed flight_x = worm.speed_x;
    Fixed flight_y = worm.speed_y;
    static_cast<void>(math::normalize(flight_x, flight_y, worm.logic_version));
    const TextRequest request{.text = text,
                              .slot = DISTANCE_SLOT,
                              .background = worm.tag_background,
                              .border = worm.tag_border,
                              .alpha = OPAQUE};
    const auto back = [](Fixed unit) {
        return static_cast<std::int32_t>(static_cast<std::uint32_t>(unit.raw()) << BEHIND);
    };
    return tag(texts, WormText::POPUP, request, list, key(worm.handle, DISTANCE_LAYER),
               Fixed::from_raw(wrapping_sub(marker_x, back(flight_x))), wrapping_sub(marker_y, back(flight_y)), 0);
}

}  // namespace wh::renderer::match_view
