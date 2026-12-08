// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's chat panel: the typed line with its cursor or a
// message in its place, and the band it sits in, framed, with the players'
// sidebar and the history.
#include <wh/renderer/match_view/hud/chat_panel.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::IndexedSurface;
using wh::renderer::match_view::ChatCursor;
using wh::renderer::match_view::ChatLine;
using wh::renderer::match_view::ChatMessage;
using wh::renderer::match_view::ChatPanelError;
using wh::renderer::match_view::ChatPanelPictures;
using wh::renderer::match_view::ChatPanelScene;
using wh::renderer::match_view::ChatText;

namespace {

constexpr std::int32_t BAD_FONT = 99;
constexpr std::int32_t ADVANCE = 3;
constexpr std::int32_t TEXT_HEIGHT = 5;

// Each character a pixel on row y + 1, three apart.
class TestText final : public ChatText {
public:
    std::string_view message(ChatMessage message) override {
        switch (message) {
        case ChatMessage::AWAY:
            return "Away";
        case ChatMessage::HINT:
            return "Hint!";
        case ChatMessage::PINNED:
            return "Pin";
        }

        return {};
    }

    std::optional<Size> measure(std::int32_t font, std::string_view text) override {
        if (font == BAD_FONT) {
            return std::nullopt;
        }

        return Size{.width = ADVANCE * static_cast<std::int32_t>(text.size()), .height = TEXT_HEIGHT};
    }

    std::optional<Size> draw(std::uint32_t font_and_flags, IndexedSurface& box, std::int32_t x, std::int32_t y,
                             std::string_view text) override {
        fonts.push_back(font_and_flags);

        if ((font_and_flags & 0xFFFFU) == BAD_FONT || (refuse_at && *refuse_at == static_cast<int>(fonts.size()))) {
            return std::nullopt;
        }

        for (std::size_t at = 0; at < text.size(); ++at) {
            box.put_pixel(x + (ADVANCE * static_cast<std::int32_t>(at)), y + 1, static_cast<std::uint8_t>(text[at]));
        }

        return Size{.width = x + (ADVANCE * static_cast<std::int32_t>(text.size())), .height = TEXT_HEIGHT};
    }

    std::vector<std::uint32_t> fonts;
    std::optional<int> refuse_at;
};

ChatLine typed_line() {
    return {.dirty = true,
            .font = 4,
            .before_cursor = "ab",
            .after_cursor = "c",
            .cursor_colour = 9,
            .background = 2,
            .width = 40,
            .height = 8};
}

ChatPanelScene scene() {
    return {.typed = ChatCursor::SHOWN,
            .typing = true,
            .fonts = {5, 6},
            .rows = 3,
            .line_height = 2,
            .column_width = 20,
            .split = 10,
            .frame_colour = 30,
            .open_colour = 31,
            .backdrop_colour = 32};
}

struct Panel {
    Panel() : box(40, 8), band(40, 80), sidebar(6, 4), history(16, 70) {
        for (std::int32_t y = 0; y < 4; ++y) {
            for (std::int32_t x = 0; x < 6; ++x) {
                sidebar.put_pixel(x, y, 50);
            }
        }

        for (std::int32_t y = 0; y < 70; ++y) {
            for (std::int32_t x = 0; x < 16; ++x) {
                history.put_pixel(x, y, 100 + (y % 50));
            }
        }
    }

    [[nodiscard]] ChatPanelPictures pictures() const { return {.sidebar = sidebar.view(), .history = history.view()}; }

    auto draw(const ChatPanelScene& panel) {
        return wh::renderer::match_view::draw_chat_panel(panel, line, box, band, ImageId{77}, pictures(), text);
    }

    IndexedSurface box;
    IndexedSurface band;
    IndexedSurface sidebar;
    IndexedSurface history;
    ChatLine line = typed_line();
    TestText text;
};

}  // namespace

TEST_CASE("the typed line shows the text around its cursor", "[hud][chat]") {
    IndexedSurface box(40, 8);
    TestText text;
    ChatLine line = typed_line();
    const auto size = wh::renderer::match_view::draw_chat_line(line, box, text, true, std::nullopt, 7, false);
    REQUIRE(size);
    CHECK(size->width == 9 + 6 + 2);
    CHECK(size->height == TEXT_HEIGHT);
    CHECK(text.fonts == std::vector<std::uint32_t>{0x10004, 0x10004});
    CHECK(box.at(0, 1) == 'a');
    CHECK(box.at(3, 1) == 'b');
    CHECK(box.at(6, 1) == 9);  // the cursor over the c
    CHECK(box.at(7, 3) == 9);
    CHECK(box.at(6, 4) == 2);  // the cursor stops a row short
    CHECK(box.at(20, 6) == 2);
    CHECK_FALSE(line.dirty);
    CHECK(line.last_cursor);

    // Nothing changed: nothing is drawn.
    const auto again = wh::renderer::match_view::draw_chat_line(line, box, text, true, std::nullopt, 7, false);
    CHECK(again->width == 17);
    CHECK(text.fonts.size() == 2);

    // The cursor gone, it is drawn without it.
    REQUIRE(wh::renderer::match_view::draw_chat_line(line, box, text, false, std::nullopt, 7, false));
    CHECK(box.at(6, 1) == 'c');
    CHECK(box.at(7, 2) == 2);
    CHECK_FALSE(line.last_cursor);
    CHECK(text.fonts.size() == 4);

    // Asked to, it redraws all the same.
    REQUIRE(wh::renderer::match_view::draw_chat_line(line, box, text, false, std::nullopt, 7, true));
    CHECK(text.fonts.size() == 6);
}

TEST_CASE("a message takes the typed line's place, centred", "[hud][chat]") {
    IndexedSurface box(40, 8);
    TestText text;
    ChatLine line = typed_line();
    line.last_cursor = true;
    const auto size = wh::renderer::match_view::draw_chat_line(line, box, text, true, ChatMessage::HINT, 7, false);
    REQUIRE(size);
    CHECK(size->width == 27 + 12);
    CHECK(text.fonts == std::vector<std::uint32_t>{0x10007});
    CHECK(box.at(12, 1) == 'H');
    CHECK_FALSE(line.last_cursor);
    CHECK(line.last_message == ChatMessage::HINT);
    // A different message is drawn again.
    REQUIRE(wh::renderer::match_view::draw_chat_line(line, box, text, false, ChatMessage::AWAY, 7, false));
    CHECK(box.at(14, 1) == 'A');
}

TEST_CASE("the typed line fails where the driver has no such font", "[hud][chat]") {
    IndexedSurface box(40, 8);
    TestText text;
    ChatLine line = typed_line();
    CHECK(wh::renderer::match_view::draw_chat_line(line, box, text, false, ChatMessage::AWAY, BAD_FONT, false) ==
          std::unexpected(ChatPanelError::TEXT_NO_FONT));
    text.refuse_at = 1;
    CHECK(wh::renderer::match_view::draw_chat_line(line, box, text, false, ChatMessage::AWAY, 7, false) ==
          std::unexpected(ChatPanelError::TEXT_NO_FONT));
    text.fonts.clear();
    CHECK(wh::renderer::match_view::draw_chat_line(line, box, text, false, std::nullopt, 7, false) ==
          std::unexpected(ChatPanelError::TEXT_NO_FONT));
    text.fonts.clear();
    text.refuse_at = 2;
    CHECK(wh::renderer::match_view::draw_chat_line(line, box, text, false, std::nullopt, 7, false) ==
          std::unexpected(ChatPanelError::TEXT_NO_FONT));
}

TEST_CASE("the closed band holds the line, the sidebar and the frame", "[hud][chat]") {
    Panel panel;
    const auto screen = panel.draw(scene());
    REQUIRE(screen);
    CHECK(screen->typed == ChatCursor::BOX_REDRAWN);  // the line was dirty
    CHECK(panel.band.at(2, 69) == 'a');   // the line at 32 rows of 2, and 4 down
    CHECK(panel.band.at(21, 66) == 50);   // the sidebar, 3 rows of 2 and 6 up from the foot
    CHECK(panel.band.at(20, 66) == 30);   // under the column's edge
    CHECK(panel.band.at(25, 75) == 32);   // the backdrop under the sidebar
    CHECK(panel.band.at(25, 79) == 30);   // the foot
    CHECK(panel.band.at(5, 75) == 30);    // the line's top edge
    CHECK(panel.band.at(39, 30) == 30);
    CHECK(panel.band.at(0, 30) == 30);
    CHECK(panel.band.at(16, 66) == 30);   // the divider
    CHECK(panel.band.at(16, 67) == 0);
    CHECK(screen->band == wh::renderer::driver::DrawImage{
                              .image = ImageId{77}, .source_right = 40, .source_bottom = 80, .blit_flags = 0x100000});
    CHECK_FALSE(screen->rule);
    CHECK_FALSE(screen->history_copied);
    CHECK(panel.line.last_cursor);  // typing, typed in and focused: the cursor shows
}

TEST_CASE("pulled down and idle, the band is the open colour and pins its message", "[hud][chat]") {
    Panel panel;
    auto open = scene();
    open.typing = false;
    open.open = true;
    open.line_empty = true;
    const auto screen = panel.draw(open);
    REQUIRE(screen);
    CHECK(panel.text.fonts == std::vector<std::uint32_t>{0x10005});  // the open font, for GAME_CHATPINNED
    CHECK(panel.line.last_message == ChatMessage::PINNED);
    CHECK(panel.band.at(21, 70) == 50);   // the sidebar the split up from the foot
    CHECK(panel.band.at(25, 79) == 31);
    CHECK(panel.band.at(16, 10) == 32);   // the divider in the backdrop
    CHECK(screen->rule == wh::renderer::driver::DrawLine{.x1 = Fixed::from_int(40), .colour = 31});
}

TEST_CASE("the band's messages and cursor follow the match's chat state", "[hud][chat]") {
    auto away = scene();
    away.away = true;
    Panel first;
    REQUIRE(first.draw(away));
    CHECK(first.line.last_message == ChatMessage::AWAY);

    auto hinting = scene();
    hinting.hinting = true;
    Panel second;
    REQUIRE(second.draw(hinting));
    CHECK(second.line.last_message == ChatMessage::HINT);

    // Open while typing: no message, and the closed font.
    auto typing_open = scene();
    typing_open.open = true;
    typing_open.line_empty = true;
    Panel third;
    third.line.dirty = false;
    third.line.last_cursor = true;
    const auto screen = third.draw(typing_open);
    REQUIRE(screen);
    CHECK(screen->typed == ChatCursor::SHOWN);
    CHECK_FALSE(third.line.last_message);
    CHECK(screen->rule);

    // Focus lost, the cursor hides until it comes back.
    auto unfocused = scene();
    unfocused.focus_lost = true;
    Panel fourth;
    REQUIRE(fourth.draw(unfocused));
    CHECK_FALSE(fourth.line.last_cursor);
    unfocused.focus_back = true;
    Panel fifth;
    REQUIRE(fifth.draw(unfocused));
    CHECK(fifth.line.last_cursor);

    // Idle and closed: the frame colour; idle, open, with text typed: no
    // message.
    auto idle = scene();
    idle.typing = false;
    Panel seventh;
    REQUIRE(seventh.draw(idle));
    CHECK(seventh.band.at(25, 79) == 30);
    idle.open = true;
    Panel eighth;
    REQUIRE(eighth.draw(idle));
    CHECK_FALSE(eighth.line.last_message);

    auto untyped = scene();
    untyped.typed = ChatCursor::HIDDEN;
    Panel sixth;
    sixth.line.dirty = false;
    REQUIRE(sixth.draw(untyped));
    CHECK_FALSE(sixth.line.last_cursor);
}

TEST_CASE("a band pulled fully down draws its rule, and the history comes in when asked", "[hud][chat]") {
    auto down = scene();
    down.slide = 0x10000;
    down.history_pending = true;
    down.history_top = 3;
    Panel panel;
    const auto screen = panel.draw(down);
    REQUIRE(screen);
    CHECK(screen->rule);
    CHECK(screen->history_copied);
    CHECK(panel.band.at(2, 1) == 103);
    CHECK(panel.band.at(14, 66) == 100 + (68 % 50));
    CHECK(panel.band.at(15, 1) == 0);  // seven short of the column
}

TEST_CASE("the band fails where its line or its history cannot be drawn", "[hud][chat]") {
    Panel no_font;
    no_font.line.font = BAD_FONT;
    CHECK(no_font.draw(scene()) == std::unexpected(ChatPanelError::TEXT_NO_FONT));

    // A line box too short for its text reads past its rows.
    Panel short_box;
    short_box.box = IndexedSurface(40, 3);
    CHECK(short_box.draw(scene()) == std::unexpected(ChatPanelError::SOURCE_OUTSIDE));

    // A sidebar whose bytes stop short of its rows.
    Panel cut_short;
    auto sidebar = cut_short.sidebar.view();
    sidebar.pixels = sidebar.pixels.first(6);
    CHECK(wh::renderer::match_view::draw_chat_panel(scene(), cut_short.line, cut_short.box, cut_short.band, ImageId{77},
                                                    {.sidebar = sidebar, .history = cut_short.history.view()},
                                                    cut_short.text) == std::unexpected(ChatPanelError::SOURCE_OUTSIDE));

    auto down = scene();
    down.history_pending = true;
    down.history_top = 10;
    Panel past;
    CHECK(past.draw(down) == std::unexpected(ChatPanelError::SOURCE_OUTSIDE));
}
