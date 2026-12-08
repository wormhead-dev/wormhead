// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/players_sidebar.hh>

#include <wh/math/wrapping.hh>
#include <wh/renderer/raster/clipped.hh>

#include <cstddef>
#include <format>
#include <string>

namespace wh::renderer::match_view {

namespace {

using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t LABEL_INSET = 2;
constexpr std::int32_t NAME_INSET = 24;
constexpr std::int32_t SQUARE_SIZE = 5;
constexpr std::int32_t SQUARE_STEP = 6;
constexpr std::int32_t SQUARE_HEIGHT = 10;
constexpr std::int32_t NO_SQUARE_WIDTH = 7;
constexpr std::int32_t FIRST_LABELLED_SLOT = 16;
constexpr std::int32_t ALERT_SPEED = 5;
constexpr std::int32_t LABEL_SPEED = 13;
constexpr std::int32_t LAG_FRAMES_OFF = 10;
constexpr std::int32_t LAG_FRAME_UNITS = 50;
constexpr std::int32_t BAR_LENGTH = 24;
constexpr std::int32_t HUNDRED = 100;
constexpr std::int32_t EXTRA_LABEL_BASE = 9;
constexpr std::int32_t SWATCH_INSET = 10;
constexpr std::int32_t SWATCH_TOP = 5;
constexpr std::int32_t SWATCH_BOTTOM = 4;

// Where a slot is drawn: its column's left and its row's top.
struct Slot {
    std::int32_t x = 0;
    std::int32_t y = 0;
};

std::expected<SidebarText::Size, SidebarError> drawn(std::optional<SidebarText::Size> size) {
    if (!size) {
        return std::unexpected(SidebarError::TEXT_NO_FONT);
    }

    return *size;
}

std::expected<std::int32_t, SidebarError> colour_at(std::span<const std::int32_t> table, std::size_t index) {
    if (index >= table.size()) {
        return std::unexpected(SidebarError::COLOUR_OUTSIDE);
    }

    return table[index];
}

// The squares of the player's teams, right-aligned on `right`, over a cleared
// strip one wider (or a blank 7 wide when it has none).
std::expected<void, SidebarError> team_squares(const SidebarScene& scene, renderer::IndexedSurface& sidebar,
                                               std::int32_t player, std::int32_t right, std::int32_t y) {
    std::int32_t count = 0;

    for (const SidebarTeam& team : scene.teams) {
        count += team.player == player ? 1 : 0;
    }

    const std::int32_t bottom = wrapping_add(scene.line_height, y);

    if (count == 0) {
        renderer::fill_rect_clipped(sidebar, wrapping_sub(right, NO_SQUARE_WIDTH), y, right, bottom,
                                    scene.backdrop_colour);
        return {};
    }

    const std::int32_t width = wrapping_mul(SQUARE_STEP, count);
    std::int32_t x = wrapping_sub(right, width);
    renderer::fill_rect_clipped(sidebar, wrapping_sub(x, 1), y, wrapping_add(x, width), bottom, scene.backdrop_colour);

    for (const SidebarTeam& team : scene.teams) {
        if (team.player != player) {
            continue;
        }

        const auto colour = colour_at(scene.colours, team.colour);
        if (!colour) {
            return std::unexpected(colour.error());
        }

        renderer::fill_rect_clipped(sidebar, x, wrapping_add(y, 1), wrapping_add(x, SQUARE_SIZE),
                                    wrapping_add(y, SQUARE_HEIGHT + 1), *colour);
        x = wrapping_add(x, SQUARE_STEP);
    }

    return {};
}

// The bar of `width` ending at `right`, and the row WA.exe draws under it with
// its ends swapped.
void lag_bar(const SidebarScene& scene, renderer::IndexedSurface& sidebar, std::int32_t right, std::int32_t width,
             std::int32_t y) {
    const std::int32_t foot = wrapping_sub(wrapping_add(scene.line_height, y), 1);
    renderer::fill_rect_clipped(sidebar, wrapping_sub(right, width), wrapping_add(y, 1), right, foot, scene.bar_colour);
    renderer::fill_row_clipped(sidebar, wrapping_sub(right, wrapping_mul(2, width)), wrapping_add(y, 1), foot,
                               scene.backdrop_colour);
}

std::int32_t name_font(const SidebarScene& scene, const SidebarPlayer& player) {
    if (scene.session) {
        if (player.dropped) {
            return scene.dropped_font;
        }

        if (!player.present) {
            return scene.plain_font;
        }

        const std::int32_t limit =
            wrapping_mul(static_cast<std::int32_t>(scene.lag_limit) - LAG_FRAMES_OFF, LAG_FRAME_UNITS);
        return player.lag_sent > limit && player.lag_received > limit ? scene.alert_font : scene.lagging_font;
    }

    return scene.playback && scene.playback_speed >= ALERT_SPEED && player.waiting ? scene.alert_font
                                                                                   : scene.plain_font;
}

bool shows_frames(const SidebarScene& scene, const SidebarPlayer& player) {
    if (scene.session) {
        return player.present;
    }

    return scene.playback && scene.show_waiting && scene.playback_speed >= LABEL_SPEED && player.waiting;
}

}  // namespace

std::expected<void, SidebarError> draw_players_sidebar(const SidebarScene& scene, renderer::IndexedSurface& sidebar,
                                                       SidebarText& text) {
    const std::int32_t width = sidebar.width();
    const std::int32_t height = sidebar.height();
    renderer::fill_rect_clipped(sidebar, 1, 1, wrapping_sub(scene.column_width, 1),
                                wrapping_add(wrapping_mul(wrapping_add(scene.blank_rows, 1), scene.line_height), 4),
                                scene.backdrop_colour);
    const auto players = static_cast<std::int32_t>(scene.players.size());
    std::int32_t slots = 0;
    const auto place = [&]() -> std::expected<Slot, SidebarError> {
        const std::int32_t down = wrapping_add(scene.slots_down, 1);
        const auto column = math::divide(slots, down);
        if (!column) {
            return std::unexpected(SidebarError::SLOT_DIVIDE_FAULT);
        }

        const std::int32_t row = wrapping_sub(slots, wrapping_mul(*column, down));
        ++slots;
        const Slot slot{.x = wrapping_mul(scene.column_width, *column),
                        .y = wrapping_add(wrapping_mul(scene.line_height, row), 1)};
        renderer::ClipRect clip{.left = slot.x,
                                .top = slot.y,
                                .right = wrapping_add(scene.column_width, slot.x),
                                .bottom = wrapping_add(scene.line_height, slot.y)};
        clip.left = clip.left < 0 ? 0 : clip.left;
        clip.top = clip.top < 0 ? 0 : clip.top;
        clip.right = clip.right > width ? width : clip.right;
        clip.bottom = clip.bottom > height ? height : clip.bottom;
        sidebar.set_clip(clip);
        return slot;
    };

    for (std::int32_t index = 0;; ++index) {
        if (scene.session && index == scene.own_player) {
            continue;
        }

        const auto placed = place();
        if (!placed) {
            return std::unexpected(placed.error());
        }

        const Slot slot = *placed;

        if (index >= players) {
            const auto extra = static_cast<std::size_t>(index - players);
            const std::int32_t colour_index = extra < scene.extra_slots.size() ? scene.extra_slots[extra] : -1;
            if (colour_index < 0) {
                break;
            }

            if (!scene.session || colour_index < FIRST_LABELLED_SLOT) {
                continue;
            }

            const std::string label = std::format("F{}:", wrapping_add(wrapping_sub(EXTRA_LABEL_BASE, players), index));
            const auto size =
                drawn(text.draw(scene.alert_font, sidebar, wrapping_add(slot.x, LABEL_INSET), slot.y, label));
            if (!size) {
                return std::unexpected(size.error());
            }

            const auto colour = colour_at(scene.colours, static_cast<std::size_t>(colour_index - FIRST_LABELLED_SLOT));
            if (!colour) {
                return std::unexpected(colour.error());
            }

            renderer::fill_rect_clipped(sidebar, wrapping_add(wrapping_add(size->width, slot.x), SWATCH_INSET),
                                        wrapping_add(slot.y, SWATCH_TOP),
                                        wrapping_sub(wrapping_add(scene.column_width, slot.x), SWATCH_INSET),
                                        wrapping_sub(wrapping_add(size->height, slot.y), SWATCH_BOTTOM), *colour);
            continue;
        }

        const SidebarPlayer& player = scene.players[static_cast<std::size_t>(index)];

        if (const auto name = drawn(
                text.draw(name_font(scene, player), sidebar, wrapping_add(slot.x, NAME_INSET), slot.y, player.name));
            !name) {
            return std::unexpected(name.error());
        }

        if (scene.session && !player.present) {
            continue;
        }

        const bool frames = shows_frames(scene, player);
        if (frames && player.labelled) {
            const std::string label = std::format("F{}:", slots);

            if (const auto drawn_label = drawn(text.draw(player.label_alert ? scene.alert_font : scene.plain_font,
                                                         sidebar, wrapping_add(slot.x, LABEL_INSET), slot.y, label));
                !drawn_label) {
                return std::unexpected(drawn_label.error());
            }
        }

        const std::int32_t right = wrapping_add(scene.column_width, slot.x);
        if (const auto squares = team_squares(scene, sidebar, index, right, slot.y); !squares) {
            return squares;
        }

        if (frames && !player.labelled) {
            const std::int32_t bar = wrapping_sub(BAR_LENGTH, wrapping_mul(BAR_LENGTH, player.bar) / HUNDRED);
            if (bar > 0) {
                lag_bar(scene, sidebar, right, bar, slot.y);
            }
        }
    }

    sidebar.set_clip({.left = 0, .top = 0, .right = width, .bottom = height});
    return {};
}

}  // namespace wh::renderer::match_view
