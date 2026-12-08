// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/chat_band.hh>

#include <wh/math/wrapping.hh>
#include <wh/renderer/match_view/hud/phone.hh>

namespace wh::renderer::match_view {

namespace {

using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

constexpr std::int32_t REST_CELLS = 32;
constexpr std::int32_t DOWN = 0x10000;
// The history's easing doubles its step while 10 or more short (/ 5 >= 2).
constexpr std::int32_t FAST_FIFTHS = 2;
constexpr std::int32_t FIFTH = 5;
// The cursor shows (1) and the box was redrawn (2).
constexpr std::int32_t SIDEBAR_PERIOD = 150;

}  // namespace

ChatBand::ChatBand(std::int32_t cell) : top_(wrapping_mul(cell, REST_CELLS)), rest_(top_) {}

void ChatBand::ease_history(std::int32_t frames, bool snap) {
    if (snap) {
        if (top_ != rest_) {
            top_ = rest_;
            history_pending_ = true;
        }

        return;
    }

    if (frames == 0) {
        return;
    }

    const std::int32_t short_by = wrapping_sub(rest_, top_);
    if (short_by <= 0) {
        return;
    }

    const std::int32_t step = wrapping_mul(frames, short_by / FIFTH >= FAST_FIFTHS ? 2 : 1);
    top_ = step < short_by ? wrapping_add(top_, step) : rest_;
    history_pending_ = true;
}

void ChatBand::blink(std::int32_t half_seconds, bool restart) {
    if (!restart && typed_ != ChatCursor::BOX_REDRAWN) {
        // An odd count of half seconds turns the cursor over.
        if ((half_seconds & 1) != 0) {
            typed_ = typed_ == ChatCursor::SHOWN ? ChatCursor::HIDDEN : ChatCursor::SHOWN;
        }
    } else {
        typed_ = ChatCursor::SHOWN;
    }
}

void ChatBand::slide(bool open, std::int32_t least, std::int32_t decay, bool snap) {
    const std::int32_t target = open ? DOWN : 0;

    if (snap) {
        slide_ = target;
    }

    if (slew_toward(target, slide_, least, decay)) {
        sidebar_due_ = true;
    }
}

void ChatBand::opened_or_shut() {
    history_pending_ = true;
    sidebar_due_ = true;
}

bool ChatBand::redraw_sidebar(std::int32_t frame) {
    if (frame % SIDEBAR_PERIOD != 0 && !sidebar_due_) {
        return false;
    }

    sidebar_due_ = false;
    return true;
}

void ChatBand::drawn(const ChatPanelScreen& screen) {
    typed_ = screen.typed;

    if (screen.history_copied) {
        history_pending_ = false;
    }
}

}  // namespace wh::renderer::match_view
