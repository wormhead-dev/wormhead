// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's keys and the camera's reading of the pointer on a displayed
// frame (the manager's messages CAMERA_POINTER and DISPLAY_FRAME, and Home's hold): the local
// actions they ask for.
#include <wh/controls/engine/local_action.hh>
#include <wh/controls/profile/default_bindings.hh>

#include <support/input_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <limits>
#include <variant>
#include <vector>

using namespace wh::controls;
using wh::controls::testing::InputMatch;

namespace {

constexpr std::int32_t PIXEL = 0x10000;
constexpr std::int32_t TIME_SCALE = 0x320000;  // 50 frames a second, 16.16

// A frame of the match, after the start's request is spent, and what it asked.
std::vector<LocalAction> frame(InputMatch& match, const EngineFrame& engine = {}) {
    match.input.frame(match.state, match.devices, engine);
    return match.input.take_local_actions();
}

// A match whose first frame has gone.
InputMatch started() {
    InputMatch match;
    match.state.frame_time_scale = TIME_SCALE;
    static_cast<void>(frame(match));
    return match;
}

// The actions of a kind among those asked.
template <typename T>
std::vector<T> only(const std::vector<LocalAction>& actions) {
    std::vector<T> found;

    for (const LocalAction& action : actions) {
        if (const auto* one = std::get_if<T>(&action)) {
            found.push_back(*one);
        }
    }

    return found;
}

void press(InputMatch& match, Key which) {
    match.key(which, false);
    match.key(which, true);
}

}  // namespace

TEST_CASE("the first frame clears the chat's entry line, and a network match's opens it") {
    InputMatch match;
    SECTION("alone") {
        CHECK(frame(match) == std::vector<LocalAction>{ClearChatLine{}});
        CHECK_FALSE(match.input.chat().open);
        CHECK(frame(match).empty());
    }

    SECTION("over a network") {
        CHECK(frame(match, {.online = true}) == std::vector<LocalAction>{OpenChat{}});
        CHECK(match.input.chat().open);
        CHECK(match.input.chat().keyboard.held());
        CHECK_FALSE(match.input.chat().pointer.held());
        CHECK(match.input.focus().keyboard.on_top(match.input.chat().keyboard));
    }
}

TEST_CASE("PageDown opens the chat line, its typed text dropped") {
    InputMatch match = started();
    static_cast<void>(match.devices.apply(TextEvent{.code_point = U'a'}));
    static_cast<void>(match.devices.apply(TextEvent{.code_point = U'b'}));
    static_cast<void>(match.devices.apply(TextEvent{.code_point = U'c'}));
    press(match, Key::PAGE_DOWN);
    SECTION("a match recorded here, its line the console's") {
        CHECK(frame(match, {.records = true}) == std::vector<LocalAction>{OpenChat{}});
        CHECK(match.input.focus().pointer.on_top(match.input.chat().pointer));
        CHECK_FALSE(match.devices.next_character());
        // Open, the console's line is the chat's own, and nothing else is read.
        press(match, Key::INSERT);
        CHECK(frame(match, {.records = true}).empty());
        CHECK(match.input.unported().empty());
    }

    SECTION("a recording played back: no places") {
        CHECK(frame(match, {.plays_back = true}) == std::vector<LocalAction>{OpenChat{}});
        CHECK_FALSE(match.input.chat().keyboard.held());
        // Open, the keys still run while it plays back.
        press(match, Key::INSERT);
        CHECK(frame(match, {.plays_back = true}) ==
              std::vector<LocalAction>{CycleScreenMode{.mode = ScreenMode::BACKGROUND}});
    }

    SECTION("a match not recorded: the keyboard's place only") {
        CHECK(frame(match) == std::vector<LocalAction>{OpenChat{}});
        CHECK(match.input.chat().keyboard.held());
        CHECK_FALSE(match.input.chat().pointer.held());
        // Open and live, nothing is read.
        press(match, Key::INSERT);
        CHECK(frame(match).empty());
    }
}

TEST_CASE("the console's line, opened again, keeps the pointer's place it has") {
    InputMatch match = started();
    press(match, Key::PAGE_DOWN);
    static_cast<void>(frame(match, {.records = true}));
    const FocusHandle place = match.input.chat().pointer;
    match.input.chat().open = false;
    match.key(Key::PAGE_DOWN, false);
    press(match, Key::PAGE_DOWN);
    static_cast<void>(frame(match, {.records = true}));
    CHECK(match.input.chat().pointer == place);
    CHECK(match.input.focus().pointer.size() == 2);
}

TEST_CASE("the console's line is refused during an instant replay, or with one asked for again") {
    InputMatch match = started();
    SECTION("replaying") { match.state.transient.sync.replaying = 1; }
    SECTION("asked again") {}
    press(match, Key::PAGE_DOWN);
    const bool replaying = match.state.transient.sync.replaying != 0;
    CHECK(frame(match, {.records = true, .replay_again = !replaying}) == std::vector<LocalAction>{ChatRefused{}});
    CHECK_FALSE(match.input.chat().open);
}

TEST_CASE("one typed character is dropped each frame the chat line is shut") {
    InputMatch match = started();
    static_cast<void>(match.devices.apply(TextEvent{.code_point = U'a'}));
    static_cast<void>(match.devices.apply(TextEvent{.code_point = U'b'}));
    static_cast<void>(frame(match));
    CHECK(match.devices.next_character() == U'b');
}

TEST_CASE("Ctrl+PageDown shows the history, Ctrl+PageUp shuts it, and Ctrl+Down and Ctrl+Up change the lines") {
    InputMatch match = started();
    ChatLine& chat = match.input.chat();
    chat.open_lines = 5;
    chat.history_lines = 4;
    chat.fewest_lines = 3;
    match.key(Key::LEFT_CTRL, true);
    // Shut, the lines stay.
    press(match, Key::DOWN);
    static_cast<void>(frame(match));
    CHECK(chat.history_lines == 4);
    match.key(Key::DOWN, false);
    press(match, Key::PAGE_DOWN);
    // A recording plays back, so the keys run with the line open too.
    const EngineFrame playing{.plays_back = true};
    static_cast<void>(frame(match, playing));
    CHECK(chat.history);
    CHECK_FALSE(chat.open);
    match.key(Key::LEFT_CTRL, false);
    press(match, Key::PAGE_DOWN);
    static_cast<void>(frame(match, playing));
    CHECK(chat.open);
    match.key(Key::PAGE_DOWN, false);
    match.key(Key::LEFT_CTRL, true);
    SECTION("open") {
        press(match, Key::DOWN);
        static_cast<void>(frame(match, playing));
        CHECK(chat.open_lines == 6);
        press(match, Key::UP);
        static_cast<void>(frame(match, playing));
        CHECK(chat.open_lines == 5);
        // Fewer lines open than the history shows: the history follows.
        chat.history_lines = 9;
        press(match, Key::UP);
        static_cast<void>(frame(match, playing));
        CHECK(chat.open_lines == 4);
        CHECK(chat.history_lines == 4);
        chat.open_lines = 3;
        chat.history_lines = 3;
        press(match, Key::UP);
        static_cast<void>(frame(match, playing));
        CHECK(chat.open_lines == 3);
        chat.open_lines = ChatLine::MOST_LINES;
        press(match, Key::DOWN);
        static_cast<void>(frame(match, playing));
        CHECK(chat.open_lines == ChatLine::MOST_LINES);
    }

    SECTION("the history alone") {
        chat.open = false;
        press(match, Key::DOWN);
        static_cast<void>(frame(match));
        CHECK(chat.history_lines == 5);
        CHECK(chat.open_lines == 5);
        // More lines in the history than open: open follows.
        press(match, Key::DOWN);
        static_cast<void>(frame(match));
        CHECK(chat.history_lines == 6);
        CHECK(chat.open_lines == 6);
        press(match, Key::UP);
        static_cast<void>(frame(match));
        CHECK(chat.history_lines == 5);
        press(match, Key::PAGE_UP);
        CHECK(frame(match) == std::vector<LocalAction>{CloseChatHistory{}});
        CHECK_FALSE(chat.history);
    }
}

TEST_CASE("over a network of three or more, the history keys wait for logic version 52") {
    InputMatch match = started();
    match.state.settings.participant_count = 3;
    match.input.chat().start_request = false;
    match.key(Key::LEFT_CTRL, true);
    press(match, Key::PAGE_DOWN);
    match.state.settings.logic_version = 51;
    static_cast<void>(frame(match, {.online = true}));
    CHECK_FALSE(match.input.chat().history);
    match.input.chat().open = false;
    match.state.settings.logic_version = 52;
    press(match, Key::PAGE_DOWN);
    static_cast<void>(frame(match, {.online = true}));
    CHECK(match.input.chat().history);
    match.input.chat().open = false;
    match.state.settings.logic_version = 51;
    match.state.settings.participant_count = 2;
    press(match, Key::PAGE_UP);
    static_cast<void>(frame(match, {.online = true}));
    CHECK_FALSE(match.input.chat().history);
}

TEST_CASE("the digits set the playback's speed, faster with 0 held, by the time scale with Shift") {
    InputMatch match = started();
    SECTION("3") {
        press(match, Key::DIGIT_3);
        CHECK(frame(match, {.plays_back = true}) ==
              std::vector<LocalAction>{PlaybackSpeed{.time_scale = PIXEL, .time_base = TIME_SCALE * 4 / 2}});
    }

    SECTION("0 and 9, held below 2^31") {
        match.state.frame_time_scale = 0x1000000;
        match.key(Key::DIGIT_0, true);
        press(match, Key::DIGIT_9);
        CHECK(frame(match, {.plays_back = true}) ==
              std::vector<LocalAction>{
                  PlaybackSpeed{.time_scale = PIXEL, .time_base = std::numeric_limits<std::int32_t>::max()}});
    }

    SECTION("Shift and 1") {
        match.key(Key::LEFT_SHIFT, true);
        press(match, Key::DIGIT_1);
        CHECK(frame(match, {.plays_back = true}) ==
              std::vector<LocalAction>{PlaybackSpeed{.time_scale = PIXEL, .time_base = TIME_SCALE}});
    }

    SECTION("no digit") { CHECK(only<PlaybackSpeed>(frame(match, {.plays_back = true})).empty()); }
    SECTION("live, nothing") {
        press(match, Key::DIGIT_3);
        CHECK(only<PlaybackSpeed>(frame(match)).empty());
    }
}

TEST_CASE("M marks the frame, S steps one, R restarts and Space skips a recording played back alone") {
    InputMatch match = started();
    match.state.data.frame.frame = 77;
    press(match, Key::M);
    press(match, Key::S);
    press(match, Key::R);
    press(match, Key::SPACE);
    SECTION("alone") {
        CHECK(frame(match, {.plays_back = true}) ==
              std::vector<LocalAction>{MarkFrame{.frame = 77}, FrameStep{}, RestartPlayback{}, SkipPlayback{}});
    }

    SECTION("with Shift, the mark cleared") {
        match.key(Key::LEFT_SHIFT, true);
        CHECK(frame(match, {.plays_back = true}) == std::vector<LocalAction>{MarkFrame{.frame = 77}, FrameStep{},
                                                                             ClearMark{}, RestartPlayback{},
                                                                             SkipPlayback{}});
    }

    SECTION("recorded here, or over a network: neither R nor Space") {
        const bool records = GENERATE(true, false);
        CHECK(frame(match, {.plays_back = true, .records = records, .online = !records}) ==
              std::vector<LocalAction>{MarkFrame{.frame = 77}, FrameStep{}});
    }
}

TEST_CASE("during an instant replay R asks for it again and Space ends its slow motion") {
    InputMatch match = started();
    match.state.transient.sync.replaying = 1;
    press(match, Key::R);
    press(match, Key::SPACE);
    SECTION("live") {
        CHECK(frame(match) == std::vector<LocalAction>{ReplayAgain{}, EndReplaySlowdown{.time_base = TIME_SCALE}});
        CHECK(match.input.local_input(match.state, match.devices).slowdown_ended);
        // Not twice before the step takes it, and not after the step.
        press(match, Key::R);
        press(match, Key::SPACE);
        CHECK(frame(match).empty());
        ++match.state.data.frame.frame;
        CHECK_FALSE(match.input.local_input(match.state, match.devices).slowdown_ended);
    }

    SECTION("with Shift, the mark cleared") {
        match.key(Key::LEFT_SHIFT, true);
        CHECK(frame(match) ==
              std::vector<LocalAction>{ClearMark{}, ReplayAgain{}, EndReplaySlowdown{.time_base = TIME_SCALE}});
    }

    SECTION("over already") {
        match.state.transient.sync.replay_slowdown_over = 1;
        CHECK(frame(match).empty());
    }
}

TEST_CASE("Insert, Delete, Shift+Alt+Delete and Alt+Delete change the screen's modes") {
    InputMatch match = started();
    press(match, Key::INSERT);
    press(match, Key::DELETE_FORWARD);
    CHECK(frame(match) == std::vector<LocalAction>{CycleScreenMode{.mode = ScreenMode::BACKGROUND},
                                                   CycleScreenMode{.mode = ScreenMode::WORM_LABELS}});
    match.key(Key::LEFT_ALT, true);
    press(match, Key::DELETE_FORWARD);
    CHECK(frame(match) == std::vector<LocalAction>{CycleScreenMode{.mode = ScreenMode::TRANSPARENT_LABELS}});
    match.key(Key::LEFT_SHIFT, true);
    press(match, Key::DELETE_FORWARD);
    CHECK(frame(match) == std::vector<LocalAction>{CycleScreenMode{.mode = ScreenMode::PRECISE_CLOCKS}});
}

TEST_CASE("Escape asks for the engine's menu once a press, chat line or not, and the frame's input never sees it") {
    InputMatch match = started();
    press(match, Key::ESCAPE);
    CHECK(match.input.menu_key(match.devices));
    CHECK_FALSE(match.input.menu_key(match.devices));
    press(match, Key::ESCAPE);
    CHECK(frame(match).empty());
    press(match, Key::PAGE_DOWN);
    CHECK(only<OpenChat>(frame(match)).size() == 1);
    press(match, Key::ESCAPE);
    CHECK(match.input.menu_key(match.devices));
}

TEST_CASE("a gamepad's east button backs out of the menu once a press; WA.exe's keys have none") {
    InputMatch match = started();
    static_cast<void>(match.devices.apply(GamepadButtonEvent{.button = GamepadButton::EAST, .down = true}));
    CHECK_FALSE(match.input.menu_back(match.devices));
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    static_cast<void>(match.devices.apply(GamepadButtonEvent{.button = GamepadButton::EAST, .down = false}));
    static_cast<void>(match.devices.apply(GamepadButtonEvent{.button = GamepadButton::EAST, .down = true}));
    CHECK(match.input.menu_back(match.devices));
    CHECK_FALSE(match.input.menu_back(match.devices));
}

TEST_CASE("the screen's modes cycle as WA.exe's") {
    CHECK(next_background(0, false) == 1);
    CHECK(next_background(0, true) == 1);
    CHECK(next_background(2, false) == 3);
    CHECK(next_background(2, true) == 4);
    CHECK(next_background(5, false) == 0);
    CHECK(next_background(-3, false) == 0);
    CHECK(next_worm_labels(2, false) == 3);
    CHECK(next_worm_labels(3, false) == 0);
    CHECK(next_worm_labels(2, true) == 0);
}

TEST_CASE("Home holds the camera while the chat line is shut") {
    InputMatch match = started();
    match.key(Key::HOME, true);
    static_cast<void>(frame(match));
    CHECK(match.input.camera_held());
    match.input.chat().open = true;
    match.key(Key::HOME, false);
    static_cast<void>(frame(match));
    CHECK(match.input.camera_held());
}

TEST_CASE("Shift+Delete toggles the energy bars in a match that is drawn") {
    InputMatch match = started();
    match.key(Key::LEFT_SHIFT, true);
    press(match, Key::DELETE_FORWARD);
    CHECK(frame(match) == std::vector<LocalAction>{ToggleEnergyBars{}});
    match.state.setup.has_display = false;
    press(match, Key::DELETE_FORWARD);
    CHECK(only<ToggleEnergyBars>(frame(match)).empty());
}

TEST_CASE("Options' CameraUnlockMouseSpeed is the pan threshold, squared within 0..0xB504") {
    CHECK(camera_unlock_threshold(DEFAULT_CAMERA_UNLOCK_SPEED) == 256);
    CHECK(camera_unlock_threshold(0) == 0);
    CHECK(camera_unlock_threshold(-3) == 0);
    CHECK(camera_unlock_threshold(0xB504) == 0x7FFEA810);
    CHECK(camera_unlock_threshold(std::numeric_limits<std::int32_t>::max()) == 0x7FFEA810);
    // Fifteen pixels a frame leave a camera at rest; sixteen move it.
    InputMatch match = started();
    match.move(15, 0);
    CHECK(frame(match, {.pan_threshold = camera_unlock_threshold(16)}).empty());
    match.move(16, 0);
    CHECK(frame(match, {.pan_threshold = camera_unlock_threshold(16)}).size() == 1);
}

TEST_CASE("the pointer moves the camera while nothing else has it") {
    InputMatch match = started();
    SECTION("past the threshold") {
        match.move(3, 4);
        CHECK(frame(match, {.pan_threshold = 25}) == std::vector<LocalAction>{CameraPan{.dx = 3, .dy = 4}});
        CHECK(match.devices.motion() == PointerMotion{});
    }

    SECTION("short of it, at rest") {
        match.move(3, 4);
        CHECK(frame(match, {.pan_threshold = 26}).empty());
    }

    SECTION("short of it, just moved") {
        match.move(3, 4);
        CHECK(frame(match, {.pan_threshold = 26, .camera_rest = 5}).size() == 1);
    }

    SECTION("not while it may not move") {
        match.move(3, 4);
        CHECK(frame(match, {.camera_rest = -1}).empty());
    }

    SECTION("dragged with the left button, it tracks the pointer") {
        match.button(MouseButton::LEFT, true);
        match.move(1, 0);
        CHECK(frame(match, {.pan_threshold = 26, .camera_rest = -1}).size() == 1);
        CHECK(match.input.camera_tracking());
    }

    SECTION("four times as far with the middle button, and again with Shift") {
        match.button(MouseButton::MIDDLE, true);
        match.key(Key::LEFT_SHIFT, true);
        match.move(1, -1);
        CHECK(frame(match) == std::vector<LocalAction>{CameraPan{.dx = 16, .dy = -16}});
    }

    SECTION("not while Home holds it") {
        match.key(Key::HOME, true);
        match.move(1, 0);
        CHECK(frame(match).empty());
    }

    SECTION("Scroll Lock tracks the pointer, but held with Ctrl it holds the camera") {
        static_cast<void>(match.devices.apply(LockEvent{.key = Key::SCROLL_LOCK, .on = true}));
        match.move(1, 0);
        CHECK(frame(match, {.pan_threshold = 26}).size() == 1);
        CHECK(match.input.camera_tracking());
        match.key(Key::LEFT_CTRL, true);
        press(match, Key::SCROLL_LOCK);
        match.key(Key::LEFT_CTRL, false);
        match.move(1, 0);
        CHECK(frame(match).empty());
    }

    SECTION("no motion") { CHECK(frame(match).empty()); }
    SECTION("up and down only") {
        match.move(0, 5);
        CHECK(frame(match) == std::vector<LocalAction>{CameraPan{.dx = 0, .dy = 5}});
    }

    SECTION("Scroll Lock does not track while Home holds the camera") {
        static_cast<void>(match.devices.apply(LockEvent{.key = Key::SCROLL_LOCK, .on = true}));
        match.key(Key::HOME, true);
        static_cast<void>(frame(match));
        CHECK_FALSE(match.input.camera_tracking());
    }

    SECTION("Ctrl with Scroll Lock, its light off: the camera moves") {
        match.key(Key::LEFT_CTRL, true);
        press(match, Key::SCROLL_LOCK);
        match.key(Key::LEFT_CTRL, false);
        static_cast<void>(match.devices.apply(LockEvent{.key = Key::SCROLL_LOCK, .on = false}));
        match.move(1, 0);
        CHECK(frame(match) == std::vector<LocalAction>{CameraPan{.dx = 1, .dy = 0}});
    }

    SECTION("another part's place on top, its motion kept") {
        FocusHandle place = match.input.focus().pointer.acquire(2);
        match.move(1, 0);
        CHECK(frame(match).empty());
        CHECK(match.devices.motion() == PointerMotion{.dx = 1});
        match.input.focus().pointer.release(place);
    }
}

TEST_CASE("over the chat line's place, the pointer still moves the camera") {
    InputMatch match = started();
    press(match, Key::PAGE_DOWN);
    static_cast<void>(frame(match, {.records = true}));
    REQUIRE(match.input.focus().pointer.on_top(match.input.chat().pointer));
    match.move(1, 0);
    CHECK(only<CameraPan>(frame(match, {.records = true})).size() == 1);
    // Below another's place, the chat line's moves nothing.
    FocusHandle above = match.input.focus().pointer.acquire(4);
    match.move(1, 0);
    CHECK(only<CameraPan>(frame(match, {.records = true})).empty());
    match.input.focus().pointer.release(above);
    match.input.focus().pointer.release(match.input.chat().pointer);
    FocusHandle place = match.input.focus().pointer.acquire(2);
    match.move(1, 0);
    CHECK(only<CameraPan>(frame(match, {.records = true})).empty());
    match.input.focus().pointer.release(place);
}

TEST_CASE("the cursor moved between steps keeps the camera on it, unless Scroll Lock holds it") {
    InputMatch match = started();
    match.start_turn();
    match.take_cursor(1, 100 * PIXEL, 50 * PIXEL);
    static_cast<void>(match.produce());
    match.move(3, 4);
    // The arrow's turn first, then the camera.
    CHECK(frame(match) == std::vector<LocalAction>{CursorArrowFaces{.team = 1, .x = 103 * PIXEL},
                                                   FollowCursor{.x = 103 * PIXEL, .y = 54 * PIXEL}});
    static_cast<void>(match.devices.apply(LockEvent{.key = Key::SCROLL_LOCK, .on = true}));
    match.move(3, 4);
    CHECK(only<FollowCursor>(frame(match)).empty());
    static_cast<void>(match.devices.apply(LockEvent{.key = Key::SCROLL_LOCK, .on = false}));
    // Unmoved, the arrow still turns each frame; the camera stays.
    const std::vector<LocalAction> still = frame(match);
    CHECK(only<FollowCursor>(still).empty());
    CHECK(only<CursorArrowFaces>(still) == std::vector{CursorArrowFaces{.team = 1, .x = 106 * PIXEL}});
}
