// SPDX-License-Identifier: GPL-3.0-or-later
#include <manager/lines.hh>

#include <manager/reaction_marks.hh>
#include <match/draws.hh>
#include <match/send.hh>

#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/status_line.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::sim {

namespace {

constexpr std::uint32_t QUEUE_SIZE = 20;
constexpr std::int32_t FADE_STEP = 19660;

}  // namespace

std::optional<std::uint32_t> post_line(MatchState& match, std::int32_t kind, bool clear) {
    LineQueue& queue = match.transient.lines;

    if (clear) {
        queue.head = queue.tail;
        queue.state = LineState::NONE;
    }

    const std::uint32_t next = (queue.head + 1) % QUEUE_SIZE;
    if (next == queue.tail) {
        return std::nullopt;
    }

    const std::uint32_t slot = queue.head;
    queue.long_hold[slot] = kind < 0 ? 1u : 0u;
    queue.head = next;
    return slot;
}

void tick_lines(Manager& manager, MatchState& match) {
    LineQueue& queue = match.transient.lines;
    if (queue.head != queue.tail) {
        const std::uint32_t waiting =
            queue.head >= queue.tail ? queue.head - queue.tail : queue.head - queue.tail + QUEUE_SIZE;
        // The more lines wait, the shorter each is held.
        std::uint32_t hold = waiting == 1 ? 1000u : waiting == 2 ? 875u : 750u;

        if (queue.state != LineState::NONE && queue.long_hold[queue.tail] != 0) {
            hold *= 3;
        }

        switch (queue.state) {
        case LineState::NONE:
            queue.state = LineState::FADING_IN;
            queue.fade = 0;
            break;
        case LineState::FADING_IN:
            queue.fade += FADE_STEP;

            if (queue.fade >= math::Fixed::ONE_RAW) {
                queue.state = LineState::HOLDING;
                queue.fade = math::Fixed::ONE_RAW;
                queue.hold_ms = 0;
            }

            break;
        case LineState::HOLDING:
            queue.hold_ms += FRAME_MS;

            if (queue.hold_ms <= hold) {
                return;
            }

            queue.state = LineState::FADING_OUT;
            break;
        case LineState::FADING_OUT:
            queue.fade -= FADE_STEP;

            if (queue.fade <= 0) {
                queue.state = LineState::NONE;
                queue.tail = (queue.tail + 1) % QUEUE_SIZE;
            }

            break;
        default:
            break;
        }
    }

    manager.frame.board_long_hold = queue.state != LineState::NONE ? queue.long_hold[queue.tail % QUEUE_SIZE] : 0;
}

bool no_lines_queued(const MatchState& match) { return match.transient.lines.head == match.transient.lines.tail; }

void say(MatchDelivery& delivery, std::int32_t kind, std::int32_t clear, const LineText& text) {
    // The line's payload: two zero words, the clear flag, the text and
    // the kind, in 20 bytes. wh-sim carries the words as keys past them.
    const Payload words = encode(StatusLineWords{.line = {.clear = clear, .kind = kind}, .text = text});
    delivery.send(delivery.objects().root(), message(delivery, MessageId::STATUS_LINE, words, 20));
}

void say_random_line(MatchDelivery& delivery, std::int32_t kind, std::int32_t list) {
    const std::uint32_t draw = draw_match_random(delivery.context()) & 0xFF;
    say(delivery, kind, 0, list == 0 ? LineText{} : LineText{.kind = LineTextKind::LIST, .id = list, .draw = draw});
}

void say_reaction(MatchDelivery& delivery, std::int32_t trigger, std::int32_t kind, std::span<const std::uint8_t> name,
                  std::int32_t list, std::int32_t number) {
    MatchState& match = delivery.context();
    const std::uint32_t draw = draw_match_random(match) & 0xFF;
    // A trigger of 0 or more goes to the line as its clear flag (it passes it
    // to the speech line); a negative one clears nothing, unless the
    // team is named with '!' and the names are not plain: then the reaction's
    // mark the draw picks does.
    std::int32_t clear = trigger >= 0 ? trigger : 0;

    if (trigger < 0 && match.setup.plain_team_names == 0 && !name.empty() && name.front() == '!') {
        // The reaction: ~trigger, 0..21 for the triggers the match sends.
        const std::int32_t reaction = ~trigger;
        const ReactionMarks marks =
            reaction_marks(match.setup.message_set, match.settings.rules(), match.setup.short_reaction_marks != 0,
                           static_cast<std::size_t>(reaction));
        clear = marks.marks.at(draw % marks.count);
    }

    say(delivery, kind, clear,
        LineText{.kind = LineTextKind::LIST, .id = list, .draw = draw, .number = number, .name = line_name(name)});
}

LineText count_left_text(std::int32_t left, bool plural) {
    // Compared as 0, then signed against 1.
    if (left == 0) {
        return {.kind = LineTextKind::STRING, .id = NONE_LEFT_STRING};
    }

    if (left <= 1) {
        return {.kind = LineTextKind::STRING, .id = ONE_LEFT_STRING};
    }

    return {.kind = LineTextKind::STRING,
            .id = SOME_LEFT_STRING,
            .number = left,
            .number_style = plural ? NumberStyle::PLURAL : NumberStyle::DIGITS};
}

std::array<std::uint8_t, 20> line_name(std::span<const std::uint8_t> name) {
    std::array<std::uint8_t, 20> copied{};
    std::ranges::copy(name.first(std::min(name.size(), copied.size())), copied.begin());
    return copied;
}

}  // namespace wh::sim
