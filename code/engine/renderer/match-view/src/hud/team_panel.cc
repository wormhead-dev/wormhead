// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/team_panel.hh>

#include <wh/math/angle.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/clipped.hh>

#include <algorithm>
#include <cstddef>
#include <span>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_neg;
using math::wrapping_sub;

constexpr std::int32_t OPAQUE = 0x10000;
constexpr std::int32_t GROUP_GAP = 3;
constexpr std::int32_t PANEL_LEFT = 0x80000;
constexpr std::int32_t FIRST_KEY = 256;
constexpr std::int32_t BLINK_FRAMES = 25;
constexpr std::int32_t BLINK_SLOT = 6;
constexpr std::int32_t NAME_GAP = 24;
constexpr std::int32_t BAR_SCALE = 100;
constexpr std::int32_t BAR_ENDS = 4;
constexpr std::int32_t STRIP_WIDTH = 0x80;
constexpr std::int32_t STRIP_SHIFT = 0x100;
constexpr std::int32_t FLAG_WIDTH = 20;
constexpr std::int32_t FLAG_HEIGHT = 17;
constexpr std::int32_t FLAME_INSET = 2;

std::int32_t whole(std::int32_t pixels) { return Fixed::from_int(pixels).raw(); }

// A 16.16 product: the low dword of the 64-bit product shifted right by 16.
std::int32_t times(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(
        static_cast<std::uint32_t>((static_cast<std::int64_t>(a) * b) >> Fixed::WHOLE_SHIFT));
}

std::size_t place(std::int32_t index) { return static_cast<std::size_t>(index); }

class Panel {
public:
    Panel(const sim::Standings& panel, const TeamPanelScene& scene, std::array<TeamBarState, 6>& bars,
          TeamPanelPictures& pictures, renderer::DrawList& list)
        : panel_(panel)
        , scene_(scene)
        , bars_(bars)
        , pictures_(pictures)
        , list_(list) {}

    // A list is the alliances (each entry a group of teams) or a group's
    // teams (each entry a team number).
    struct List {
        const sim::StandingsList* entries;
        bool alliances;
    };

    [[nodiscard]] List top() const { return {&panel_.alliances, true}; }

    // A node's height; a group adds a 3-pixel gap, a team is one line.
    [[nodiscard]] std::int32_t height(List list) const {
        std::int32_t total = 0;

        for (std::int32_t index = 0; index < list.entries->count; ++index) {
            total = wrapping_add(total, child_height(list, index));
        }

        return total;
    }

    // The node's drawing.
    std::expected<void, TeamPanelError> render(List list, std::int32_t x, std::int32_t y, std::int32_t& depth,
                                               std::int32_t available) {
        const sim::StandingsList& node = *list.entries;
        for (std::int32_t index = 0; index < node.count; ++index) {
            y = wrapping_add(y, whole(child_drop(list, index)));
        }

        y = wrapping_add(y, whole(drop(list)));

        for (std::int32_t index = 0; index < node.count; ++index) {
            y = wrapping_sub(y, whole(child_drop(list, index)));
            std::int32_t offset_x = 0;
            std::int32_t offset_y = 0;

            if (node.swap_index < 0) {
                if (node.drop_state == sim::DropState::FALLING && index == node.drop_index) {
                    offset_y = wrapping_mul(node.drop_progress, available);
                }
            } else if (index == node.swap_index || index == wrapping_add(node.swap_index, 1)) {
                const bool upper = index == node.swap_index;
                const std::int32_t partner = whole(child_height(list, upper ? index + 1 : index - 1));
                const bool odd = (node.swap_index & 1) != 0;
                const std::int32_t sideways = (odd == upper) ? wrapping_neg(partner) : partner;
                const Fixed sine = math::sine(math::Angle{static_cast<std::uint16_t>(node.swap_progress / 2)});
                offset_x = times(sine.raw(), sideways);
                offset_y =
                    upper ? times(partner, node.swap_progress) : wrapping_neg(times(partner, node.swap_progress));
            }

            // A bouncing entry is not drawn; its drop already moved y.
            if (node.drop_state != sim::DropState::BOUNCING || index != node.drop_index) {
                const auto drawn =
                    render_child(list, index, wrapping_add(x, offset_x), wrapping_add(y, offset_y), depth, available);
                if (!drawn) {
                    return drawn;
                }
            }

            const std::int32_t below = child_height(list, index);
            y = wrapping_add(y, whole(below));
            available = wrapping_sub(available, below);
        }

        return {};
    }

private:
    [[nodiscard]] List group(std::int32_t alliance) const { return {&panel_.teams.at(place(alliance)), false}; }

    [[nodiscard]] std::int32_t child_height(List list, std::int32_t index) const {
        const std::int32_t entry = list.entries->entries.at(place(index));
        return list.alliances ? wrapping_add(height(group(entry)), GROUP_GAP) : scene_.line_height;
    }

    // Only while bouncing, the dropping entry's height scaled by the fall; a
    // team has none.
    [[nodiscard]] std::int32_t drop(List list) const {
        if (list.entries->drop_state != sim::DropState::BOUNCING) {
            return 0;
        }

        return times(child_height(list, list.entries->drop_index), list.entries->drop_progress);
    }

    [[nodiscard]] std::int32_t child_drop(List list, std::int32_t index) const {
        return list.alliances ? drop(group(list.entries->entries.at(place(index)))) : 0;
    }

    std::expected<void, TeamPanelError> render_child(List list, std::int32_t index, std::int32_t x, std::int32_t y,
                                                     std::int32_t& depth, std::int32_t available) {
        const std::int32_t entry = list.entries->entries.at(place(index));

        if (list.alliances) {
            return render(group(entry), x, y, depth, available);
        }

        return render_team(entry, x, y, depth);
    }

    void push(std::int32_t y, renderer::SortKey key, std::int32_t x, renderer::ImageId image, std::int32_t top,
              std::int32_t width, std::int32_t height) {
        static_cast<void>(list_.push(renderer::ScreenImage{.key = key,
                                                           .x = Fixed::from_raw(x),
                                                           .y = Fixed::from_raw(y),
                                                           .image = image,
                                                           .source_top = top,
                                                           .source_right = width,
                                                           .source_bottom = height,
                                                           .blit_flags = 0}));
    }

    // The bar's drawing.
    std::expected<void, TeamPanelError> render_team(std::int32_t team, std::int32_t x, std::int32_t y,
                                                    std::int32_t& depth) {
        const TeamBarLook& look = scene_.teams.at(place(team - 1));
        TeamBarState& state = bars_.at(place(team - 1));
        const std::int32_t line = scene_.line_height;
        y = wrapping_add(y, whole(line / 2));
        const std::int32_t highlight = look.active && ((scene_.frame / BLINK_FRAMES) & 1) != 0 ? 1 : 0;
        const renderer::SortKey key{wrapping_sub(FIRST_KEY, depth)};

        if (!look.name_hidden && scene_.names_shown) {
            const auto named = pictures_.name(team, {.text = look.name,
                                                     .slot = highlight != 0 ? BLINK_SLOT : look.colour_slot,
                                                     .background = scene_.outer,
                                                     .border = scene_.border,
                                                     .alpha = OPAQUE});
            if (!named) {
                return std::unexpected(named.error() == TextImageError::NO_FONT
                                           ? TeamPanelError::NAME_NO_FONT
                                           : TeamPanelError::NAME_FONT_OUT_OF_TABLE);
            }

            push(y, key, wrapping_sub(x, whole(wrapping_add(named->width, NAME_GAP)) / 2), named->image, 0,
                 named->width, named->height);
        }

        std::int32_t width = wrapping_add(wrapping_mul(look.health, BAR_SCALE) >> Fixed::WHOLE_SHIFT, BAR_ENDS);
        renderer::IndexedSurface& bar = pictures_.bar(team);
        if (width != state.width || highlight != state.highlight) {
            draw_bar_frame(bar, scene_.border, highlight != 0 ? scene_.highlight : look.fill, scene_.outer, width,
                           line + 1);
            state = {.width = width, .highlight = highlight};
        }

        if (look.flame != 0) {
            if (const auto flames = pictures_.flames(look.flame <= 1 ? 1 : 0)) {
                const auto burnt = renderer::blit_rect(bar, {.x = FLAME_INSET,
                                                             .y = FLAME_INSET,
                                                             .width = width - (2 * FLAME_INSET),
                                                             .height = line - 3,
                                                             .source = *flames,
                                                             .source_x = ((flames->width - width) / 2) + 1,
                                                             .source_y = 1,
                                                             .table = nullptr,
                                                             .transform = 0});
                if (!burnt) {
                    return std::unexpected(TeamPanelError::FLAMES_OUTSIDE);
                }

                bar.put_pixel(FLAME_INSET, FLAME_INSET, scene_.outer);
                bar.put_pixel(width - 3, FLAME_INSET, scene_.outer);
                bar.put_pixel(FLAME_INSET, line - 2, scene_.outer);
                bar.put_pixel(width - 3, line - 2, scene_.outer);
            }
        }

        // The bar in strips of at most 128 pixels, each further strip 128
        // pixels on and half a pixel higher, its index the source row too.
        std::int32_t shift = look.flag ? FLAG_WIDTH : 0;
        std::int32_t rise = 0;

        for (std::int32_t strip = 0; width > 0 && strip < line + 1; ++strip) {
            const std::int32_t drawn = std::min(width, STRIP_WIDTH);
            push(wrapping_sub(y, rise / 2), key, wrapping_add(x, whole(drawn + shift + BAR_ENDS) / 2),
                 pictures_.bar_image(team), strip, drawn, line + 1);
            rise = wrapping_add(rise, Fixed::ONE_RAW);
            width -= STRIP_WIDTH;
            shift += STRIP_SHIFT;
        }

        if (look.flag && !look.name_hidden) {
            push(y, key, x, *look.flag, 0, FLAG_WIDTH, FLAG_HEIGHT);
        }

        ++depth;
        return {};
    }

    const sim::Standings& panel_;
    const TeamPanelScene& scene_;
    std::array<TeamBarState, 6>& bars_;
    TeamPanelPictures& pictures_;
    renderer::DrawList& list_;
};

}  // namespace

void draw_bar_frame(renderer::IndexedSurface& bar, std::int32_t border, std::int32_t fill, std::int32_t outer,
                    std::int32_t width, std::int32_t height) {
    const std::int32_t right_edge = width;
    const std::int32_t bottom_edge = height;
    const std::int32_t right = width - 1;
    const std::int32_t bottom = height - 1;
    renderer::fill_rect_clipped(bar, 0, 0, right_edge, bottom_edge, outer);
    renderer::fill_row_clipped(bar, 1, right, 0, border);
    renderer::fill_row_clipped(bar, 1, right, bottom, border);
    renderer::fill_column_clipped(bar, 0, 1, bottom, border);
    renderer::fill_column_clipped(bar, right, 1, bottom, border);
    bar.put_pixel(1, 1, border);
    bar.put_pixel(width - 2, 1, border);
    bar.put_pixel(1, height - 2, border);
    bar.put_pixel(width - 2, height - 2, border);
    renderer::fill_rect_clipped(bar, 2, 2, width - 2, height - 2, fill);
    bar.put_pixel(2, 2, outer);
    bar.put_pixel(width - 3, 2, outer);
    bar.put_pixel(2, height - 3, outer);
    bar.put_pixel(width - 3, height - 3, outer);
    bar.put_pixel(0, 0, 0);
    bar.put_pixel(right, 0, 0);
    bar.put_pixel(0, bottom, 0);
    bar.put_pixel(right, bottom, 0);
}

std::expected<void, TeamPanelError> draw_team_panel(const sim::Standings& panel, const TeamPanelScene& scene,
                                                    std::array<TeamBarState, 6>& bars, TeamPanelPictures& pictures,
                                                    renderer::DrawList& list) {
    Panel walk(panel, scene, bars, pictures, list);
    // Kept up to the lowest, then down to the highest (which wins when they
    // cross).
    const std::int32_t slide = std::min(std::max(scene.slide, scene.slide_low), scene.slide_high);
    const std::int32_t height = walk.height(walk.top());
    const std::int32_t top =
        wrapping_sub(whole(wrapping_add(scene.screen_height / 2, 1)), wrapping_mul(slide, wrapping_add(height, 1)));
    std::int32_t depth = 0;
    return walk.render(walk.top(), PANEL_LEFT, top, depth, height);
}

}  // namespace wh::renderer::match_view
