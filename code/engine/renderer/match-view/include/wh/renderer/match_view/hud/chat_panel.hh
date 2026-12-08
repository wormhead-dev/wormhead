// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's chat panel at the top of the screen (the engine's
// band, the frame's last direct draw): the chat history and the line being
// typed in its left column, the players' sidebar right of it, framed in the
// panel's colours, all drawn into the panel's own picture, which then goes to
// the screen. The typed line is its own small picture (the line box): the text
// before and after the cursor, or a message centred in its place.
#pragma once

#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/resolve/driver_call.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>

namespace wh::renderer::match_view {

// What the line box shows instead of the typed text: the language file's
// GAME_AWAY (id 1751), GAME_CHATHINT (1752) or GAME_CHATPINNED (1753).
enum class ChatMessage : std::uint16_t {
    AWAY = 1751,
    HINT = 1752,
    PINNED = 1753,
};

// The display driver's text, as the line box asks it: a string's size and a
// string drawn into the box (the font word's bits 16..23 its flags). Each fails
// on a font outside the driver's table.
class ChatText {
public:
    struct Size {
        std::int32_t width = 0;
        std::int32_t height = 0;
    };

    virtual ~ChatText() = default;

    [[nodiscard]] virtual std::string_view message(ChatMessage message) = 0;
    [[nodiscard]] virtual std::optional<Size> measure(std::int32_t font, std::string_view text) = 0;
    // The size it reports back: how far the drawing reached and the line's
    // height, as the game's string drawing writes them.
    [[nodiscard]] virtual std::optional<Size> draw(std::uint32_t font_and_flags, renderer::IndexedSurface& box,
                                                   std::int32_t x, std::int32_t y, std::string_view text) = 0;

protected:
    ChatText() = default;
    ChatText(const ChatText&) = default;
    ChatText(ChatText&&) = default;
    ChatText& operator=(const ChatText&) = default;
    ChatText& operator=(ChatText&&) = default;
};

// The line box's own state.
struct ChatLine {
    bool dirty = false;               // set when the typed text changes
    std::int32_t font = 0;            // the typed text's font
    std::string_view before_cursor{};  // the typed text, from its start to the cursor
    std::string_view after_cursor{};   // from the cursor to its end
    std::int32_t cursor_colour = 0;
    std::int32_t background = 0;
    std::int32_t width = 0;           // the box picture's size
    std::int32_t height = 0;
    // What the last drawing showed, to skip the next if nothing changed: the
    // cursor, the message and the size drawn.
    bool last_cursor = false;
    std::optional<ChatMessage> last_message{};
    std::int32_t drawn_width = 0;
    std::int32_t drawn_height = 0;
};

enum class ChatPanelError : std::uint8_t {
    // The text's font is outside the driver's table: WA.exe leaves the
    // size unwritten and draws on with whatever it held.
    TEXT_NO_FONT,
    // A blit read past its picture (renderer::BlitFault).
    SOURCE_OUTSIDE,
};

// Draws the line box when anything changed (or when `redraw`), and reports the
// size drawn.
[[nodiscard]] std::expected<ChatText::Size, ChatPanelError> draw_chat_line(ChatLine& line,
                                                                           renderer::IndexedSurface& box,
                                                                           ChatText& text, bool cursor,
                                                                           std::optional<ChatMessage> message,
                                                                           std::int32_t message_font, bool redraw);

// The typed line's cursor.
enum class ChatCursor : std::int32_t {
    HIDDEN = 0,
    SHOWN = 1,
    BOX_REDRAWN = 2,  // the line box was dirty: shown, and kept on until the next restart
};

struct ChatPanelScene {
    // BOX_REDRAWN while the line box is dirty; the cursor shows unless it is
    // HIDDEN.
    ChatCursor typed = ChatCursor::HIDDEN;
    bool typing = false;
    bool open = false;             // the panel pulled down
    bool focus_lost = false;
    bool focus_back = false;
    // The match's chat state, as the front end holds it.
    bool away = false;
    bool hinting = false;
    bool line_empty = false;       // the line box's store ends at 0: nothing typed
    std::array<std::int32_t, 2> fonts{};  // the message font, open and not typing, else
    std::int32_t rows = 0;         // the panel's rows
    std::int32_t line_height = 0;
    std::int32_t column_width = 0;  // the chat column, the sidebar right of it
    std::int32_t slide = 0;        // 16.16: 1.0 pulled fully down
    std::int32_t split = 0;        // the frame's argument: the band's height on screen
    bool history_pending = false;  // the history picture to copy in
    std::int32_t history_top = 0;  // its first row
    std::int32_t frame_colour = 0;
    std::int32_t open_colour = 0;
    std::int32_t backdrop_colour = 0;
};

// The pictures the band is made of besides the line box: the players' sidebar
// and the chat history, copied in.
struct ChatPanelPictures {
    renderer::ImageView sidebar{};
    renderer::ImageView history{};
};

// What the frame's driver then draws: the band at the top left, and while the
// panel is down or open, a rule along its foot.
struct ChatPanelScreen {
    renderer::driver::DrawImage band{};
    // Drawn after the view centre and clip are reset to the whole screen.
    std::optional<renderer::driver::DrawLine> rule{};
    ChatCursor typed = ChatCursor::HIDDEN;  // the cursor afterwards
    bool history_copied = false;   // the copy flag cleared
};

// The band drawn, with the line box's picture redrawn as draw_chat_line does;
// `band_image` names the band to the driver.
[[nodiscard]] std::expected<ChatPanelScreen, ChatPanelError> draw_chat_panel(
    const ChatPanelScene& scene, ChatLine& line, renderer::IndexedSurface& box, renderer::IndexedSurface& band,
    renderer::ImageId band_image, const ChatPanelPictures& pictures, ChatText& text);

}  // namespace wh::renderer::match_view
