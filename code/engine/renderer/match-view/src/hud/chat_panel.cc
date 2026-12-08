// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/chat_panel.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/hud/chat_layout.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/clipped.hh>

namespace wh::renderer::match_view {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::uint32_t BOX_FONT_FLAGS = 0x10000;
constexpr std::int32_t HISTORY_ROWS = 32;
constexpr std::uint32_t BAND_BLIT_FLAGS = 0x100000;

std::expected<void, ChatPanelError> blit(renderer::IndexedSurface& band, std::int32_t x, std::int32_t y,
                                         std::int32_t width, std::int32_t height, const renderer::ImageView& source,
                                         std::int32_t source_y) {
    const auto drawn = renderer::blit_rect(
        band, {.x = x, .y = y, .width = width, .height = height, .source = source, .source_y = source_y});
    if (!drawn) {
        return std::unexpected(ChatPanelError::SOURCE_OUTSIDE);
    }

    return {};
}

std::expected<ChatText::Size, ChatPanelError> drawn(std::optional<ChatText::Size> size) {
    if (!size) {
        return std::unexpected(ChatPanelError::TEXT_NO_FONT);
    }

    return *size;
}

}  // namespace

std::expected<ChatText::Size, ChatPanelError> draw_chat_line(ChatLine& line, renderer::IndexedSurface& box,
                                                             ChatText& text, bool cursor,
                                                             std::optional<ChatMessage> message,
                                                             std::int32_t message_font, bool redraw) {
    if (!line.dirty && cursor == line.last_cursor && !redraw && message == line.last_message) {
        return ChatText::Size{.width = line.drawn_width, .height = line.drawn_height};
    }

    renderer::fill_rect_clipped(box, 0, 0, line.width, line.height, line.background);
    ChatText::Size size;

    if (message) {
        const std::string_view words = text.message(*message);
        const auto measured = drawn(text.measure(message_font, words));
        if (!measured) {
            return measured;
        }

        const std::int32_t x = wrapping_sub(line.width, measured->width) / 2;
        const auto shown =
            drawn(text.draw(static_cast<std::uint32_t>(message_font) | BOX_FONT_FLAGS, box, x, 0, words));
        if (!shown) {
            return shown;
        }

        size = {.width = wrapping_add(shown->width, x), .height = shown->height};
        line.last_cursor = false;
    } else {
        const std::uint32_t font = static_cast<std::uint32_t>(line.font) | BOX_FONT_FLAGS;
        const auto before = drawn(text.draw(font, box, 0, 0, line.before_cursor));
        if (!before) {
            return before;
        }

        const std::int32_t at_cursor = before->width;
        const auto after = drawn(text.draw(font, box, at_cursor, 0, line.after_cursor));
        if (!after) {
            return after;
        }

        if (cursor) {
            const std::int32_t bottom = wrapping_sub(after->height, 1);
            renderer::fill_column_clipped(box, at_cursor, 1, bottom, line.cursor_colour);
            renderer::fill_column_clipped(box, wrapping_add(at_cursor, 1), 1, bottom, line.cursor_colour);
        }

        size = {.width = wrapping_add(after->width, wrapping_add(at_cursor, 2)), .height = after->height};
        line.last_cursor = cursor;
    }

    line.drawn_width = size.width;
    line.drawn_height = size.height;
    line.dirty = false;
    line.last_message = message;
    return size;
}

std::expected<ChatPanelScreen, ChatPanelError> draw_chat_panel(const ChatPanelScene& scene, ChatLine& line,
                                                               renderer::IndexedSurface& box,
                                                               renderer::IndexedSurface& band,
                                                               renderer::ImageId band_image,
                                                               const ChatPanelPictures& pictures, ChatText& text) {
    constexpr std::int32_t LINE_INSET = 4;
    constexpr std::int32_t SIDEBAR_MARGIN = 6;
    constexpr std::int32_t FOOT_RISE = 3;
    constexpr std::int32_t DIVIDER_INSET = 4;
    constexpr std::int32_t HISTORY_INSET = 7;
    ChatPanelScreen screen{.typed = scene.typed};

    if (line.dirty) {
        screen.typed = ChatCursor::BOX_REDRAWN;
    }

    const bool cursor = (!scene.focus_lost || scene.focus_back) && scene.typing && screen.typed != ChatCursor::HIDDEN;
    const bool idle_open = !scene.typing && scene.open;
    std::optional<ChatMessage> message;

    if (scene.away) {
        message = ChatMessage::AWAY;
    } else if (scene.hinting) {
        message = ChatMessage::HINT;
    } else if (idle_open && scene.line_empty) {
        message = ChatMessage::PINNED;
    }

    const std::int32_t colour = idle_open ? scene.open_colour : scene.frame_colour;
    const std::int32_t font = scene.fonts.at(idle_open ? 0 : 1);

    const auto typed = draw_chat_line(line, box, text, cursor, message, font, scene.history_pending);
    if (!typed) {
        return std::unexpected(typed.error());
    }

    const std::int32_t history_height = wrapping_mul(scene.line_height, HISTORY_ROWS);
    if (const auto put = blit(band, 2, wrapping_add(history_height, LINE_INSET), chat_line_width(scene.column_width),
                              typed->height, box.view(), 0);
        !put) {
        return std::unexpected(put.error());
    }

    const std::int32_t width = band.width();
    const std::int32_t height = band.height();
    const std::int32_t sidebar_top =
        !scene.open && scene.slide != Fixed::ONE_RAW
            ? wrapping_sub(wrapping_sub(height, wrapping_mul(wrapping_add(scene.rows, 1), scene.line_height)),
                           SIDEBAR_MARGIN)
            : wrapping_sub(height, scene.split);
    if (const auto put = blit(band, scene.column_width, sidebar_top, pictures.sidebar.width, pictures.sidebar.height,
                              pictures.sidebar, 0);
        !put) {
        return std::unexpected(put.error());
    }

    renderer::fill_rect_clipped(band, scene.column_width, wrapping_add(sidebar_top, pictures.sidebar.height), width,
                                height, scene.backdrop_colour);
    renderer::fill_row_clipped(band, 0, width, wrapping_sub(height, 1), colour);
    renderer::fill_row_clipped(band, 0, scene.column_width,
                               wrapping_sub(wrapping_sub(height, scene.line_height), FOOT_RISE), colour);
    renderer::fill_column_clipped(band, scene.column_width, 0, height, colour);
    renderer::fill_column_clipped(band, wrapping_sub(width, 1), 0, height, colour);
    renderer::fill_column_clipped(band, 0, 0, height, colour);
    renderer::fill_column_clipped(band, wrapping_sub(scene.column_width, DIVIDER_INSET), 0,
                                  wrapping_add(history_height, FOOT_RISE),
                                  scene.open && !scene.typing ? scene.backdrop_colour : colour);

    if (scene.history_pending) {
        if (const auto put = blit(band, 2, 1, wrapping_sub(scene.column_width, HISTORY_INSET),
                                  wrapping_add(history_height, 2), pictures.history, scene.history_top);
            !put) {
            return std::unexpected(put.error());
        }

        screen.history_copied = true;
    }

    screen.band = {.image = band_image, .source_right = width, .source_bottom = height, .blit_flags = BAND_BLIT_FLAGS};

    if (scene.open || scene.slide == Fixed::ONE_RAW) {
        screen.rule = renderer::driver::DrawLine{.x1 = Fixed::from_int(width), .colour = colour};
    }

    return screen;
}

}  // namespace wh::renderer::match_view
