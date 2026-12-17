// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/teams/team_draw.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/angle.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/raster/clipped.hh>
#include <wh/sim/state/rules.hh>

#include <format>
#include <utility>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_sub;

constexpr std::int32_t OPAQUE = 0x10000;
constexpr std::int32_t BLINK_FRAMES = 25;

std::int32_t shifted(std::int32_t pixels) { return Fixed::from_int(pixels).raw(); }

}  // namespace

std::expected<std::optional<StripSize>, renderer::BlitFault> compose_strip(renderer::IndexedSurface& picture,
                                                                           StripState& state, std::uint32_t mask,
                                                                           const StripIcons& icons,
                                                                           StripColours colours) {
    constexpr std::int32_t CELL = 28;
    constexpr std::int32_t FRAME = 2;
    constexpr std::int32_t ICON_INSET = 2;

    if (mask == 0) {
        return std::nullopt;
    }

    if (mask == state.shown_mask) {
        return state.size;
    }

    const auto shown = [&](std::size_t bit) { return (mask & (1U << bit)) != 0 && icons.at(bit).has_value(); };
    std::int32_t count = 0;

    for (std::size_t bit = 0; bit < STRIP_ICON_COUNT; ++bit) {
        count += shown(bit) ? 1 : 0;
    }

    state.size = {.width = (count * CELL) + FRAME, .height = CELL + FRAME};
    const std::int32_t right = state.size.width - 1;
    const std::int32_t bottom = state.size.height - 1;
    renderer::fill_rect_clipped(picture, 0, 0, state.size.width, state.size.height, colours.inside);
    renderer::fill_row_clipped(picture, 1, right, 0, colours.border);
    renderer::fill_column_clipped(picture, 0, 1, bottom, colours.border);
    renderer::fill_column_clipped(picture, right, 1, bottom, colours.border);
    renderer::fill_row_clipped(picture, 1, right, bottom, colours.border);
    picture.put_pixel(0, 0, 0);
    picture.put_pixel(right, 0, 0);
    picture.put_pixel(0, bottom, 0);
    picture.put_pixel(right, bottom, 0);
    std::int32_t column = 0;

    for (std::size_t bit = 0; bit < STRIP_ICON_COUNT; ++bit) {
        const std::optional<renderer::ImageView>& icon = icons.at(bit);
        if ((mask & (1U << bit)) == 0 || !icon) {
            continue;
        }

        const auto copied = renderer::blit_rect(picture, {.x = (column * CELL) + 1,
                                                          .y = 1,
                                                          .width = CELL,
                                                          .height = CELL,
                                                          .source = *icon,
                                                          .source_x = ICON_INSET,
                                                          .source_y = ICON_INSET});
        if (!copied) {
            return std::unexpected(copied.error());
        }

        ++column;
    }

    state.shown_mask = mask;
    return state.size;
}

std::expected<void, renderer::BlitFault> draw_team_strip(const TeamStripScene& team, renderer::IndexedSurface& picture,
                                                         StripState& state, const StripIcons& icons,
                                                         StripColours colours, renderer::DrawList& list) {
    constexpr std::int32_t KEY = 3;
    constexpr std::int32_t SLIDE_ROOM = 30;
    constexpr std::int32_t LEFT_OF_CENTRE = 10;
    constexpr std::int32_t ABOVE_CENTRE = 23;
    constexpr std::uint32_t FLAGS = 1;

    if (team.slide == 0) {
        return {};
    }

    const auto size = compose_strip(picture, state, team.flags, icons, colours);
    if (!size) {
        return std::unexpected(size.error());
    }

    if (!*size) {
        return {};
    }

    const auto [width, height] = **size;
    const auto still_out = static_cast<std::int64_t>(wrapping_sub(Fixed::ONE_RAW, team.slide));
    const auto slide =
        static_cast<std::int32_t>((still_out * shifted(wrapping_add(width, SLIDE_ROOM))) >> Fixed::WHOLE_SHIFT);
    const std::int32_t x =
        wrapping_add(slide, shifted(wrapping_sub(wrapping_sub(team.screen_width / 2, width / 2), LEFT_OF_CENTRE)));
    const std::int32_t y = shifted(wrapping_sub(wrapping_sub(team.screen_height / 2, height / 2), ABOVE_CENTRE));
    static_cast<void>(list.push(renderer::ScreenImage{.key = renderer::SortKey{KEY},
                                                      .x = Fixed::from_raw(x),
                                                      .y = Fixed::from_raw(y),
                                                      .image = team.image,
                                                      .source_top = 0,
                                                      .source_right = width,
                                                      .source_bottom = height,
                                                      .blit_flags = FLAGS}));
    return {};
}

std::int32_t draw_team_cursor(const TeamCursorScene& team, renderer::DrawList& list) {
    constexpr std::int32_t MARK_KEY = 0x18001;
    constexpr std::int32_t CURSOR_KEY = 0x18000;
    constexpr std::int32_t TARGET_KEY = 0x40001;
    constexpr std::int32_t MARK_SPRITES = std::to_underlying(ids::Sprite::MARKERR);    // the team's mark, by colour
    constexpr std::int32_t CURSOR_SPRITES = std::to_underlying(ids::Sprite::CURSORR);  // the team's cursor, by colour
    constexpr std::uint32_t WORM_TARGET = std::to_underlying(ids::Sprite::WBRTH1);  // Teleport's worm outline
    constexpr std::uint32_t FADED = 0x8000000;
    constexpr std::int32_t LEAN = 200;
    constexpr std::int32_t QUARTER_PHASE = 4;
    constexpr std::uint32_t RADIUS_SHIFT = 4;  // 16 pixels out
    if (team.hidden) {
        return 0;
    }

    if (team.marked) {
        static_cast<void>(list.push(
            renderer::WorldSprite{.key = renderer::SortKey{MARK_KEY},
                                  .x = team.mark_x,
                                  .y = team.mark_y,
                                  .sprite = static_cast<std::uint32_t>(wrapping_add(team.colour, MARK_SPRITES)),
                                  .phase = team.mark_phase},
            true));
    }

    if (!team.aiming && !team.placing) {
        return 0;
    }

    const std::uint32_t flags = team.aiming && team.sound_held ? FADED : 0;
    const std::int32_t leaned = team.cursor_x.raw() >= team.view_x.raw() ? -LEAN : LEAN;

    if (team.weapon == ids::Weapon::TELEPORT && team.worm_awaiting_spawn) {
        if (sim::Rules{team.logic_version}.teleport_target_outlined()) {
            static_cast<void>(list.push(renderer::WorldSprite{.key = renderer::SortKey{TARGET_KEY},
                                                              .x = team.cursor_x,
                                                              .y = team.cursor_y,
                                                              .sprite = flags | WORM_TARGET,
                                                              .phase = team.mark_phase / QUARTER_PHASE},
                                        true));
        }
    } else if (team.weapon == ids::Weapon::GIRDER || team.weapon == ids::Weapon::BRIDGEKIT) {
        static_cast<void>(list.push(renderer::WorldImage{.key = renderer::SortKey{TARGET_KEY},
                                                         .x = team.cursor_x,
                                                         .y = team.cursor_y,
                                                         .image = team.picture.image,
                                                         .source_right = team.picture.width,
                                                         .source_bottom = team.picture.height,
                                                         .blit_flags = flags},
                                    true));

        if (team.preview == 0) {
            return leaned;
        }
    }

    const math::Angle angle{static_cast<std::uint16_t>(team.angle)};
    const auto out = [](Fixed along) {
        return static_cast<std::int32_t>(static_cast<std::uint32_t>(along.raw()) << RADIUS_SHIFT);
    };
    static_cast<void>(list.push(
        renderer::WorldSprite{.key = renderer::SortKey{CURSOR_KEY},
                              .x = Fixed::from_raw(wrapping_sub(team.cursor_x.raw(), out(math::sine(angle)))),
                              .y = Fixed::from_raw(wrapping_sub(team.cursor_y.raw(), out(math::cosine(angle)))),
                              .sprite = flags | static_cast<std::uint32_t>(wrapping_add(team.colour, CURSOR_SPRITES)),
                              .phase = team.angle},
        true));
    return leaned;
}

std::string ready_text(const ReadyPromptScene& team) {
    constexpr std::int32_t MS_A_SECOND = 1000;
    return std::format("{} : {} {}", team.team_name, wrapping_add(team.countdown_ms, MS_A_SECOND - 1) / MS_A_SECOND,
                       team.ready_label);
}

std::expected<void, TextImageError> draw_ready_prompt(const ReadyPromptScene& team, ReadyPicture& picture,
                                                      renderer::DrawList& list) {
    constexpr std::int32_t BELOW_TOP = 64;
    constexpr std::int32_t CALM_SLOT = 6;

    if (team.countdown_ms == 0) {
        return {};
    }

    const std::int32_t slot = ((team.frame_count / BLINK_FRAMES) & 1) != 0 ? team.colour : CALM_SLOT;
    const std::string text = ready_text(team);
    const auto drawn = picture.render(
        {.text = text, .slot = slot, .background = team.background, .border = team.border, .alpha = OPAQUE});
    if (!drawn) {
        return std::unexpected(drawn.error());
    }

    static_cast<void>(
        list.push(renderer::ScreenImage{.key = renderer::SortKey{0},
                                        .x = Fixed{},
                                        .y = Fixed::from_raw(shifted(wrapping_sub(BELOW_TOP, team.screen_height / 2))),
                                        .image = drawn->image,
                                        .source_top = 0,
                                        .source_right = drawn->width,
                                        .source_bottom = drawn->height,
                                        .blit_flags = 0}));
    return {};
}

}  // namespace wh::renderer::match_view
