// SPDX-License-Identifier: GPL-3.0-or-later
#include <engine/engine_keys.hh>

#include <engine/chat.hh>

#include <wh/controls/engine/local_action.hh>
#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace wh::controls {

namespace {

constexpr std::int32_t HALF_ONE = math::Fixed::ONE_RAW / 2;
constexpr std::int32_t FAST_FACTOR = 4;
constexpr std::uint8_t HISTORY_KEYS_PARTICIPANTS = 2;
// The digits' speeds: 1 to 9, the next nine with 0 held.
constexpr std::int32_t SPEED_DIGITS = 9;

[[nodiscard]] Action offset(Action first, std::int32_t index) {
    return static_cast<Action>(std::to_underlying(first) + index);
}

// The chat line is the console of a match recorded here, without a network.
[[nodiscard]] bool console(const EngineFrame& frame) { return !frame.online && frame.records; }

// The replay's slow motion is over, in the match or by a Space since the last
// step.
[[nodiscard]] bool slowdown_over(const ProduceContext& context, const EngineInput& engine) {
    return context.match.transient.sync.replay_slowdown_over != 0 ||
           engine.slowdown_ended == context.match.data.frame.frame;
}

// PageDown, or the start's request, with the chat line shut.
void open_chat(ProduceContext& context, const EngineFrame& frame, EngineInput& engine) {
    ChatLine& chat = engine.chat;

    // WA.exe also asks that the line be shut, which the console's always is
    // here: open, its line is read on its own.
    if (console(frame) && (frame.replay_again || context.match.transient.sync.replaying != 0)) {
        context.actions.emplace_back(ChatRefused{});
        return;
    }

    context.actions.emplace_back(OpenChat{});

    while (context.devices.next_character()) {
    }

    chat.open = true;

    if (frame.plays_back) {
        return;
    }

    chat.keyboard = context.focus.keyboard.acquire(CHAT_KEYBOARD_PRIORITY);

    if (console(frame) && !chat.pointer.held()) {
        chat.pointer = context.focus.pointer.acquire(CHAT_POINTER_PRIORITY);
    }
}

// The playback's keys, while a recording plays back or an instant replay plays.
void playback_keys(ProduceContext& context, const EngineFrame& frame, EngineInput& engine) {
    const sim::MatchState& match = context.match;
    std::int32_t digit = 1;
    while (digit <= SPEED_DIGITS && !context.pressed_once(offset(Action::REPLAY_SPEED_0, digit))) {
        ++digit;
    }

    if (digit <= SPEED_DIGITS) {
        if (context.held(Action::REPLAY_SPEED_0)) {
            digit += SPEED_DIGITS;
        }

        const std::uint16_t speed = PLAYBACK_SPEEDS[static_cast<std::size_t>(digit - 1)];

        if (context.held(Action::SPEED_MODIFIER)) {
            context.actions.emplace_back(
                PlaybackSpeed{.time_scale = speed * HALF_ONE, .time_base = match.frame_time_scale});
        } else {
            // A signed product halved toward zero, held below 2^31 only.
            const std::int64_t half = static_cast<std::int64_t>(match.frame_time_scale) * speed / 2;
            context.actions.emplace_back(PlaybackSpeed{.time_scale = math::Fixed::ONE_RAW,
                                                       .time_base = half > std::numeric_limits<std::int32_t>::max()
                                                                        ? std::numeric_limits<std::int32_t>::max()
                                                                        : static_cast<std::int32_t>(half)});
        }
    }

    if (context.pressed(Action::MARK_FRAME)) {
        context.actions.emplace_back(MarkFrame{.frame = match.data.frame.frame});
    }

    if (context.pressed(Action::FRAME_STEP)) {
        context.actions.emplace_back(FrameStep{});
    }

    const bool alone = frame.plays_back && !frame.records && !frame.online;
    const bool replaying = match.transient.sync.replaying != 0;
    if (alone && context.pressed_once(Action::INSTANT_REPLAY)) {
        if (context.held(Action::SPEED_MODIFIER)) {
            context.actions.emplace_back(ClearMark{});
        }

        context.actions.emplace_back(RestartPlayback{});
    } else if (replaying && !slowdown_over(context, engine) && context.pressed_once(Action::INSTANT_REPLAY)) {
        if (context.held(Action::SPEED_MODIFIER)) {
            context.actions.emplace_back(ClearMark{});
        }

        context.actions.emplace_back(ReplayAgain{});
    }

    if (alone && context.pressed_once(Action::SKIP_REPLAY)) {
        context.actions.emplace_back(SkipPlayback{});
    } else if (replaying && !slowdown_over(context, engine) && context.pressed_once(Action::SKIP_REPLAY)) {
        engine.slowdown_ended = match.data.frame.frame;
        context.actions.emplace_back(EndReplaySlowdown{.time_base = match.frame_time_scale});
    }
}

}  // namespace

// The history shown or shut, and the lines either shows.
void chat_keys(ProduceContext& context, const EngineFrame& frame, ChatLine& chat) {
    const sim::Settings& settings = context.match.settings;
    if (settings.rules().history_keys_online() || !frame.online ||
        settings.participant_count <= HISTORY_KEYS_PARTICIPANTS) {
        if (context.pressed_once(Action::CHAT_HISTORY_OPEN)) {
            chat.history = true;
            chat.start_request = false;
        }

        if (context.pressed_once(Action::CHAT_HISTORY_CLOSE)) {
            chat.history = false;
            context.actions.emplace_back(CloseChatHistory{});
        }
    }

    if (!chat.open && !chat.history) {
        return;
    }

    if (context.pressed(Action::CHAT_MORE_LINES)) {
        std::int32_t& lines = chat.open ? chat.open_lines : chat.history_lines;
        if (lines < ChatLine::MOST_LINES) {
            ++lines;
        }

        if (!chat.open && chat.open_lines < chat.history_lines) {
            chat.open_lines = chat.history_lines;
        }
    }

    if (context.pressed(Action::CHAT_FEWER_LINES)) {
        std::int32_t& lines = chat.open ? chat.open_lines : chat.history_lines;
        if (lines > chat.fewest_lines) {
            --lines;
        }

        if (chat.open && chat.history_lines > chat.open_lines) {
            chat.history_lines = chat.open_lines;
        }
    }
}

void hold_camera(ProduceContext& context, EngineInput& engine) {
    if (!engine.chat.open) {
        engine.camera_held = context.held(Action::CAMERA_LOCK);
    }
}

void energy_bars_key(ProduceContext& context) {
    if (context.match.setup.has_display && context.pressed_once(Action::TOGGLE_ENERGY_BARS)) {
        context.actions.emplace_back(ToggleEnergyBars{});
    }
}

void pan_camera(ProduceContext& context, const EngineFrame& frame, EngineInput& engine, FocusHandle place) {
    const PointerReading reading = context.pointer.read(context.devices);
    const bool dragging = reading.buttons.has(PointerButton::PRIMARY);
    engine.camera_tracking = dragging || (context.held(Action::CAMERA_SCROLL_LOCK) && !engine.camera_held);
    std::int32_t dx = reading.motion.dx;
    std::int32_t dy = reading.motion.dy;

    if (reading.buttons.has(PointerButton::TERTIARY)) {
        dx = math::wrapping_mul(dx, FAST_FACTOR);
        dy = math::wrapping_mul(dy, FAST_FACTOR);
    }

    if (context.held(Action::CURSOR_FAST)) {
        dx = math::wrapping_mul(dx, FAST_FACTOR);
        dy = math::wrapping_mul(dy, FAST_FACTOR);
    }

    if (!context.focus.pointer.on_top(place) &&
        (!engine.chat.pointer.held() || !context.focus.pointer.on_top(engine.chat.pointer))) {
        return;
    }

    Pointer::commit(context.devices);

    if (!dragging &&
        ((context.devices.scroll_lock_with_ctrl() && context.held(Action::CAMERA_SCROLL_LOCK)) || engine.camera_held)) {
        return;
    }

    if (!engine.camera_tracking) {
        if (frame.camera_rest < 0) {
            return;
        }

        // Squared, in 32 bits as WA.exe's multiply.
        const std::int32_t distance = math::wrapping_add(math::wrapping_mul(dy, dy), math::wrapping_mul(dx, dx));
        if (frame.camera_rest == 0 && distance < frame.pan_threshold) {
            return;
        }
    }

    if (dx == 0 && dy == 0) {
        return;
    }

    context.actions.emplace_back(CameraPan{.dx = dx, .dy = dy});
}

void engine_keys(ProduceContext& context, const EngineFrame& frame, EngineInput& engine) {
    ChatLine& chat = engine.chat;

    if (console(frame)) {
        if (chat.open) {
            chat_frame(context, frame, engine);
            return;
        }

        context.panel_chose = false;
    }

    if (chat.open && !frame.plays_back) {
        return;
    }

    static_cast<void>(context.devices.next_character());

    if (!frame.online && chat.start_request) {
        chat.start_request = false;
        context.actions.emplace_back(ClearChatLine{});
    }

    chat_keys(context, frame, chat);

    if (chat.start_request || context.pressed_once(Action::OPEN_CHAT)) {
        open_chat(context, frame, engine);
        return;
    }

    if (frame.plays_back || context.match.transient.sync.replaying != 0) {
        playback_keys(context, frame, engine);
    }

    if (context.pressed(Action::CYCLE_BACKGROUND)) {
        context.actions.emplace_back(CycleScreenMode{.mode = ScreenMode::BACKGROUND});
    }

    if (context.pressed(Action::CYCLE_WORM_LABELS)) {
        context.actions.emplace_back(CycleScreenMode{.mode = ScreenMode::WORM_LABELS});
    }

    if (context.pressed_once(Action::TOGGLE_PRECISE_CLOCKS)) {
        context.actions.emplace_back(CycleScreenMode{.mode = ScreenMode::PRECISE_CLOCKS});
    }

    if (context.pressed_once(Action::TOGGLE_TRANSPARENT_LABELS)) {
        context.actions.emplace_back(CycleScreenMode{.mode = ScreenMode::TRANSPARENT_LABELS});
    }
}

}  // namespace wh::controls
