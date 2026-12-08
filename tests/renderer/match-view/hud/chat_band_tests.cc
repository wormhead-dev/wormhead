// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's chat band in motion: the slide, the history's top
// easing to its rest, the cursor's blink and the sidebar's redraws.
#include <wh/renderer/match_view/hud/chat_band.hh>

#include <catch2/catch_test_macros.hpp>

using wh::renderer::match_view::ChatBand;
using wh::renderer::match_view::ChatCursor;

TEST_CASE("the history rests 32 cells down; a post moves it up and it eases back", "[chat-band]") {
    ChatBand band(12);
    CHECK(band.top() == 384);
    CHECK_FALSE(band.history_pending());
    // At rest nothing moves.
    band.ease_history(3, false);
    CHECK_FALSE(band.history_pending());
    band.posted(360);
    // No whole frame passed: it waits.
    band.ease_history(0, false);
    CHECK(band.top() == 360);
    // 24 short: twice the frames.
    band.ease_history(3, false);
    CHECK(band.top() == 366);
    CHECK(band.history_pending());
    band.posted(380);
    // 4 short: once the frames, and not past the rest.
    band.ease_history(3, false);
    CHECK(band.top() == 383);
    band.ease_history(3, false);
    CHECK(band.top() == 384);
}

TEST_CASE("a snap puts the history at its rest at once, marking it only when it moved", "[chat-band]") {
    ChatBand band(12);
    band.ease_history(1, true);
    CHECK_FALSE(band.history_pending());
    band.posted(0);
    band.ease_history(0, true);
    CHECK(band.top() == 384);
    CHECK(band.history_pending());
}

TEST_CASE("the cursor turns with odd half seconds and shows again after a redraw or a gap", "[chat-band]") {
    ChatBand band(12);
    CHECK(band.typed() == ChatCursor::HIDDEN);
    band.blink(1, false);
    CHECK(band.typed() == ChatCursor::SHOWN);
    band.blink(2, false);
    CHECK(band.typed() == ChatCursor::SHOWN);
    band.blink(3, false);
    CHECK(band.typed() == ChatCursor::HIDDEN);
    band.blink(0, true);
    CHECK(band.typed() == ChatCursor::SHOWN);
    band.drawn({.typed = ChatCursor::BOX_REDRAWN});
    band.blink(1, false);
    CHECK(band.typed() == ChatCursor::SHOWN);
}

TEST_CASE("the band slides down while the line is open; at rest the sidebar is due", "[chat-band]") {
    ChatBand band(12);
    CHECK(band.redraw_sidebar(1));
    CHECK_FALSE(band.redraw_sidebar(1));
    band.slide(true, 0x1000, 0x8000, false);
    CHECK(band.slide_amount() == 0x8000);
    CHECK_FALSE(band.sidebar_due());
    band.slide(true, 0x1000, 0x8000, false);
    CHECK(band.slide_amount() == 0xC000);
    band.slide(false, 0x1000, 0x8000, true);
    CHECK(band.slide_amount() == 0);
    CHECK(band.sidebar_due());
    // Every 150th frame redraws it anyway.
    CHECK(band.redraw_sidebar(7));
    CHECK_FALSE(band.redraw_sidebar(151));
    CHECK(band.redraw_sidebar(300));
}

TEST_CASE("the line's keys mark the history, opening and shutting the sidebar too; a copy clears it", "[chat-band]") {
    ChatBand band(12);
    static_cast<void>(band.redraw_sidebar(1));
    band.history_changed();
    CHECK(band.history_pending());
    CHECK_FALSE(band.sidebar_due());
    band.drawn({.typed = ChatCursor::SHOWN, .history_copied = false});
    CHECK(band.history_pending());
    band.drawn({.typed = ChatCursor::SHOWN, .history_copied = true});
    CHECK_FALSE(band.history_pending());
    band.opened_or_shut();
    CHECK(band.history_pending());
    CHECK(band.sidebar_due());
}
