// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/chat_host.hh>

#include <wh/assets/text/font.hh>
#include <wh/renderer/match_view/hud/chat_history.hh>
#include <wh/renderer/match_view/hud/menu_view.hh>
#include <wh/sdl/input/clipboard.hh>
#include <wh/sdl/input/text.hh>

namespace wh::game {

ScreenChatHost::ScreenChatHost(std::int32_t screen_width, std::int32_t screen_height,
                               const renderer::match_view::FontTextDriver& fonts)
    : fonts_(fonts)
    , screen_height_(screen_height)
    , line_font_(renderer::match_view::chat_fonts(screen_height).everyone)
    , chat_font_(renderer::match_view::chat_fonts(screen_height).whisper_sent)
    , line_width_(renderer::match_view::chat_line_width(screen_width, screen_height)) {}

bool ScreenChatHost::has_glyph(std::uint8_t character) const {
    const assets::Font* const font = fonts_.font(chat_font_);
    return font != nullptr && font->char_advance(character).has_value();
}

std::int32_t ScreenChatHost::width(std::string_view text) const {
    // Without the font WA.exe compares a width it never wrote.
    const auto size = renderer::match_view::measure_text(fonts_, line_font_, text);
    return size ? size->width : 0;
}

std::u32string ScreenChatHost::clipboard() const { return sdl::code_points(sdl::clipboard_text()); }

}  // namespace wh::game
