// SPDX-License-Identifier: GPL-3.0-or-later
#include <controls/control_rows.hh>

#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/actions/modifier.hh>
#include <wh/controls/actions/trigger.hh>
#include <wh/controls/events/control.hh>
#include <wh/controls/events/gamepad_axis.hh>
#include <wh/controls/events/gamepad_button.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/mouse_button.hh>
#include <wh/controls/profile/default_bindings.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using wh::app::bind_row;
using wh::app::bindable;
using wh::app::control_label;
using wh::app::control_rows;
using wh::app::ControlDevice;
using wh::app::device_of;
using wh::app::row_has;
using wh::app::row_text;
using wh::controls::Action;
using wh::controls::BindingSet;
using wh::controls::Control;
using wh::controls::GamepadAxis;
using wh::controls::GamepadButton;
using wh::controls::Key;
using wh::controls::Modifier;
using wh::controls::MouseButton;
using wh::controls::Trigger;

namespace {

std::size_t row_named(std::string_view name) {
    const auto rows = control_rows();
    const auto found = std::ranges::find(rows, name, &wh::app::ControlRow::name);
    REQUIRE(found != rows.end());
    return static_cast<std::size_t>(found - rows.begin());
}

std::vector<Control> controls_of(const BindingSet& set, Action action) {
    std::vector<Control> controls;
    for (const Trigger& trigger : set.triggers(action)) {
        controls.push_back(trigger.control);
    }

    return controls;
}

}  // namespace

TEST_CASE("the controls rows show the default keys and buttons", "[app]") {
    const BindingSet set = wh::controls::default_bindings();
    CHECK(row_text(set, row_named("Walk left"), ControlDevice::KEYBOARD) == "Left");
    CHECK(row_text(set, row_named("Walk left"), ControlDevice::GAMEPAD) == "D-pad left / Left stick left");
    CHECK(row_text(set, row_named("Aim up"), ControlDevice::GAMEPAD) == "Left stick up");
    CHECK(row_text(set, row_named("Jump"), ControlDevice::KEYBOARD) == "Enter / Keypad Enter");
    CHECK(row_text(set, row_named("Jump"), ControlDevice::GAMEPAD) == "B");
    CHECK(row_text(set, row_named("Fire"), ControlDevice::KEYBOARD) == "Space");
    CHECK(row_text(set, row_named("Fire"), ControlDevice::GAMEPAD) == "A");
    CHECK(row_text(set, row_named("Keep facing"), ControlDevice::KEYBOARD) == "Left Shift / Right Shift");
    CHECK(row_text(set, row_named("Weapon panel"), ControlDevice::KEYBOARD) == "Right mouse button");
    CHECK(row_text(set, row_named("Weapon panel"), ControlDevice::GAMEPAD) == "Y");
    CHECK(row_text(set, row_named("Pick and aim at"), ControlDevice::KEYBOARD) == "Left mouse button");
    CHECK(row_text(set, row_named("Pick and aim at"), ControlDevice::GAMEPAD) == "RB");
    // WA's digits, - and + do these on the keyboard; the gamepad steps them.
    CHECK(row_text(set, row_named("Next fuse or count"), ControlDevice::KEYBOARD) == "1 to 5");
    CHECK(row_text(set, row_named("Next fuse or count"), ControlDevice::GAMEPAD) == "D-pad up");
    CHECK(row_text(set, row_named("Switch the bounce"), ControlDevice::KEYBOARD) == "- / +");
    CHECK(row_text(set, row_named("Switch the bounce"), ControlDevice::GAMEPAD) == "D-pad down");
    CHECK(row_text(set, row_named("Pause menu"), ControlDevice::KEYBOARD) == "Escape");
    CHECK(row_text(set, row_named("Pause menu"), ControlDevice::GAMEPAD) == "Start");
    // The mouse's wheel zooms, whatever keys do.
    CHECK(row_text(set, row_named("Zoom in"), ControlDevice::KEYBOARD) == "Mouse wheel up");
    CHECK(row_text(set, row_named("Zoom in"), ControlDevice::GAMEPAD) == "RT");
    CHECK(row_text(set, row_named("Zoom out"), ControlDevice::KEYBOARD) == "Mouse wheel down");
    CHECK(row_text(set, row_named("Zoom out"), ControlDevice::GAMEPAD) == "LT");
    CHECK(row_text(set, row_named("Move the view"), ControlDevice::KEYBOARD) == "Mouse");
    CHECK(row_text(set, row_named("Move the view"), ControlDevice::GAMEPAD) == "Right stick");
    // The keys do with WA's panel what they do in WA: the walk's close it.
    CHECK(row_text(set, row_named("Weapon panel close"), ControlDevice::KEYBOARD) == "None");
    CHECK(row_text(set, row_named("Weapon panel close"), ControlDevice::GAMEPAD) == "B");
    // The screen's keys, each with the Shift and Alt it needs.
    CHECK(row_text(set, row_named("Detail level"), ControlDevice::KEYBOARD) == "Insert");
    CHECK(row_text(set, row_named("Worm tags"), ControlDevice::KEYBOARD) == "Delete");
    CHECK(row_text(set, row_named("See-through tags"), ControlDevice::KEYBOARD) == "Alt+Delete");
    CHECK(row_text(set, row_named("Energy bars"), ControlDevice::KEYBOARD) == "Shift+Delete");
    CHECK(row_text(set, row_named("Precise clocks"), ControlDevice::KEYBOARD) == "Shift+Alt+Delete");
    CHECK(row_text(set, row_named("Precise clocks"), ControlDevice::GAMEPAD) == "None");
    // A replay's: WA's digits, S and M.
    CHECK(row_text(set, row_named("Speed 1x"), ControlDevice::KEYBOARD) == "1");
    CHECK(row_text(set, row_named("Speed 1.5x"), ControlDevice::KEYBOARD) == "2");
    CHECK(row_text(set, row_named("Speed 16x"), ControlDevice::KEYBOARD) == "9");
    CHECK(row_text(set, row_named("Faster speeds"), ControlDevice::KEYBOARD) == "0");
    CHECK(row_text(set, row_named("Pause and step"), ControlDevice::KEYBOARD) == "S");
    CHECK(row_text(set, row_named("Mark the frame"), ControlDevice::KEYBOARD) == "M");
    CHECK(row_text(set, row_named("Mark the frame"), ControlDevice::GAMEPAD) == "None");
    // The chat's, with the Ctrl they need.
    CHECK(row_text(set, row_named("Open the chat line"), ControlDevice::KEYBOARD) == "Page Down");
    CHECK(row_text(set, row_named("Close the chat line"), ControlDevice::KEYBOARD) == "Page Up");
    CHECK(row_text(set, row_named("Show chat history"), ControlDevice::KEYBOARD) == "Ctrl+Page Down");
    CHECK(row_text(set, row_named("Hide chat history"), ControlDevice::KEYBOARD) == "Ctrl+Page Up");
    CHECK(row_text(set, row_named("More chat lines"), ControlDevice::KEYBOARD) == "Ctrl+Down");
    CHECK(row_text(set, row_named("Fewer chat lines"), ControlDevice::KEYBOARD) == "Ctrl+Up");
    CHECK(row_text(set, row_named("Fewer chat lines"), ControlDevice::GAMEPAD) == "None");
    CHECK(row_text(set, control_rows().size(), ControlDevice::KEYBOARD) == "None");
    CHECK(row_text(BindingSet{}, row_named("Fire"), ControlDevice::GAMEPAD) == "None");
    CHECK(row_text(BindingSet{}, row_named("Move the view"), ControlDevice::GAMEPAD) == "None");
}

TEST_CASE("the controls rows tell a key or a mouse button from a gamepad's", "[app]") {
    CHECK(device_of(Key::A) == ControlDevice::KEYBOARD);
    CHECK(device_of(MouseButton::LEFT) == ControlDevice::KEYBOARD);
    CHECK(device_of(GamepadButton::SOUTH) == ControlDevice::GAMEPAD);
    CHECK(device_of(Control::axis(GamepadAxis::LEFT_X, false)) == ControlDevice::GAMEPAD);
}

TEST_CASE("a controls row takes any key, mouse button, button, stick or trigger of its device but Escape and Guide",
          "[app]") {
    const wh::app::ControlRow& fire = control_rows()[row_named("Fire")];
    CHECK(bindable(Key::A, fire, ControlDevice::KEYBOARD));
    CHECK(bindable(MouseButton::MIDDLE, fire, ControlDevice::KEYBOARD));
    CHECK(bindable(GamepadButton::START, fire, ControlDevice::GAMEPAD));
    CHECK_FALSE(bindable(Key::A, fire, ControlDevice::GAMEPAD));
    CHECK_FALSE(bindable(GamepadButton::SOUTH, fire, ControlDevice::KEYBOARD));
    CHECK_FALSE(bindable(Key::ESCAPE, fire, ControlDevice::KEYBOARD));
    CHECK_FALSE(bindable(GamepadButton::GUIDE, fire, ControlDevice::GAMEPAD));
    CHECK_FALSE(bindable(Key::NONE, fire, ControlDevice::KEYBOARD));
    const GamepadAxis axis = GENERATE(GamepadAxis::LEFT_X, GamepadAxis::LEFT_Y, GamepadAxis::RIGHT_X,
                                      GamepadAxis::RIGHT_Y, GamepadAxis::LEFT_TRIGGER, GamepadAxis::RIGHT_TRIGGER);
    const bool positive = GENERATE(false, true);
    CAPTURE(axis, positive);
    CHECK(bindable(Control::axis(axis, positive), fire, ControlDevice::GAMEPAD));
    // The view's row takes a stick alone.
    const bool stick = axis != GamepadAxis::LEFT_TRIGGER && axis != GamepadAxis::RIGHT_TRIGGER;
    const wh::app::ControlRow& view = control_rows()[row_named("Move the view")];
    CHECK(bindable(Control::axis(axis, positive), view, ControlDevice::GAMEPAD) == stick);
    CHECK_FALSE(bindable(GamepadButton::SOUTH, view, ControlDevice::GAMEPAD));
}

TEST_CASE("a controls row bound to a key takes it alone, keeping the gamepad's", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    REQUIRE(bind_row(set, row_named("Fire"), ControlDevice::KEYBOARD, Key::LEFT_CTRL));
    for (const Action action : {Action::FIRE, Action::UNKNOWN_WA_15, Action::SKIP_REPLAY}) {
        CHECK(controls_of(set, action).front() == Control(Key::LEFT_CTRL));
        CHECK_FALSE(std::ranges::contains(controls_of(set, action), Control(Key::SPACE)));
    }

    CHECK(controls_of(set, Action::FIRE) == std::vector<Control>{Key::LEFT_CTRL, GamepadButton::SOUTH});
    CHECK(row_text(set, row_named("Fire"), ControlDevice::KEYBOARD) == "Left Ctrl");
    CHECK(row_text(set, row_named("Fire"), ControlDevice::GAMEPAD) == "A");
}

TEST_CASE("a controls row bound to a button takes it alone, keeping the keys", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    REQUIRE(bind_row(set, row_named("Jump"), ControlDevice::GAMEPAD, GamepadButton::LEFT_SHOULDER));
    CHECK(controls_of(set, Action::JUMP) ==
          std::vector<Control>{Key::RETURN, Key::KP_ENTER, GamepadButton::LEFT_SHOULDER});
    CHECK(controls_of(set, Action::MENU_BACK) == std::vector<Control>{GamepadButton::LEFT_SHOULDER});
    // Next worm's button, which it took.
    CHECK(controls_of(set, Action::NEXT_WORM) == std::vector<Control>{Key::TAB});
    CHECK(row_text(set, row_named("Next worm"), ControlDevice::GAMEPAD) == "None");
}

TEST_CASE("a controls row's key comes off the other rows, as one in a match", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    // Right Shift is Left Shift in a match: Keep facing gives up both.
    REQUIRE(bind_row(set, row_named("Backflip"), ControlDevice::KEYBOARD, Key::RIGHT_SHIFT));
    CHECK(controls_of(set, Action::LOCK_FACING) == std::vector<Control>{GamepadButton::LEFT_STICK});
    CHECK(set.triggers(Action::SPEED_MODIFIER).empty());
    CHECK(set.triggers(Action::CURSOR_FAST).empty());

    // The weapon panel's own keep theirs.
    REQUIRE(bind_row(set, row_named("Walk left"), ControlDevice::GAMEPAD, GamepadButton::DPAD_UP));
    CHECK(set.triggers(Action::WEAPON_SETTING_NEXT).empty());
    CHECK(std::ranges::contains(controls_of(set, Action::PANEL_UP), Control(GamepadButton::DPAD_UP)));
}

TEST_CASE("the weapon panel's rows take its buttons among themselves", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    REQUIRE(bind_row(set, row_named("Weapon panel close"), ControlDevice::GAMEPAD, GamepadButton::WEST));
    REQUIRE(bind_row(set, row_named("Weapon panel pick"), ControlDevice::GAMEPAD, GamepadButton::EAST));
    REQUIRE(bind_row(set, row_named("Weapon panel pick"), ControlDevice::KEYBOARD, Key::RETURN));
    CHECK(controls_of(set, Action::PANEL_CLOSE) == std::vector<Control>{GamepadButton::WEST});
    CHECK(controls_of(set, Action::PANEL_PICK) == std::vector<Control>{Key::RETURN, GamepadButton::EAST});
    // The match's rows keep theirs.
    CHECK(controls_of(set, Action::JUMP).back() == Control(GamepadButton::EAST));
    CHECK(controls_of(set, Action::BACKFLIP).back() == Control(GamepadButton::WEST));
}

TEST_CASE("the aim's hold follows the aim's rows, the keys first", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    REQUIRE(bind_row(set, row_named("Aim up"), ControlDevice::KEYBOARD, Key::W));
    REQUIRE(bind_row(set, row_named("Aim down"), ControlDevice::GAMEPAD, GamepadButton::DPAD_DOWN));
    CHECK(controls_of(set, Action::AIM_HOLD) ==
          std::vector<Control>{Key::W, Key::DOWN, Control::axis(GamepadAxis::LEFT_Y, false), GamepadButton::DPAD_DOWN});
}

TEST_CASE("a controls row refuses what it may not take, changing nothing", "[app]") {
    const BindingSet defaults = wh::controls::default_bindings();
    BindingSet set = defaults;
    // Past the last row, a device with no actions, a control of the other
    // device or one the match keeps, a weapon's key or the middle mouse
    // button, and a button for a stick.
    CHECK_FALSE(bind_row(set, control_rows().size(), ControlDevice::KEYBOARD, Key::A));
    CHECK_FALSE(bind_row(set, row_named("Move the view"), ControlDevice::KEYBOARD, Key::A));
    CHECK_FALSE(bind_row(set, row_named("Next fuse or count"), ControlDevice::KEYBOARD, Key::A));
    CHECK_FALSE(bind_row(set, row_named("Switch the bounce"), ControlDevice::KEYBOARD, Key::A));
    CHECK_FALSE(bind_row(set, row_named("Move the view"), ControlDevice::GAMEPAD, GamepadButton::SOUTH));
    CHECK_FALSE(bind_row(set, row_named("Fire"), ControlDevice::KEYBOARD, GamepadButton::SOUTH));
    CHECK_FALSE(bind_row(set, row_named("Fire"), ControlDevice::KEYBOARD, Key::ESCAPE));
    CHECK_FALSE(bind_row(set, row_named("Fire"), ControlDevice::KEYBOARD, MouseButton::MIDDLE));
    const Key weapon_key = GENERATE(Key::F1, Key::DIGIT_1, Key::MINUS, Key::T);
    CHECK_FALSE(bind_row(set, row_named("Fire"), ControlDevice::KEYBOARD, weapon_key));
    CHECK(set == defaults);
}

TEST_CASE(
    "every row of the match and the panel takes a button, and a key but where WA's keys do it, the view's row a stick",
    "[app]") {
    const auto rows = control_rows();
    for (std::size_t row = 0; row < rows.size(); ++row) {
        CAPTURE(rows[row].name);
        BindingSet set = wh::controls::default_bindings();
        if (rows[row].stick) {
            CHECK(rows[row].keys.empty());
            CHECK(bind_row(set, row, ControlDevice::GAMEPAD, Control::axis(GamepadAxis::LEFT_Y, true)));
            continue;
        }

        if (rows[row].keys.empty()) {
            CHECK_FALSE(rows[row].keys_fixed.empty());
            CHECK_FALSE(bind_row(set, row, ControlDevice::KEYBOARD, Key::Q));
            CHECK(row_text(set, row, ControlDevice::KEYBOARD) == rows[row].keys_fixed);
        } else {
            // The open chat line types its Q.
            const bool typing = rows[row].part == wh::app::ControlPart::CHAT;
            const Key key = typing ? Key::PAUSE : Key::Q;
            const std::string label = typing ? "Pause" : "Q";
            CHECK(bind_row(set, row, ControlDevice::KEYBOARD, key));
            CHECK(row_text(set, row, ControlDevice::KEYBOARD) ==
                  (rows[row].keys_also.empty() ? label : std::format("{} / {}", rows[row].keys_also, label)));
        }

        CHECK(bind_row(set, row, ControlDevice::GAMEPAD, Control::axis(GamepadAxis::RIGHT_TRIGGER, true)));
        CHECK(row_text(set, row, ControlDevice::GAMEPAD) == "RT");
    }
}

TEST_CASE("a mouse button is the keyboard's: it takes the row's keys' place, and comes off another row", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    REQUIRE(bind_row(set, row_named("Jump"), ControlDevice::KEYBOARD, MouseButton::RIGHT));
    CHECK(controls_of(set, Action::JUMP) == std::vector<Control>{MouseButton::RIGHT, GamepadButton::EAST});
    CHECK(controls_of(set, Action::POINTER_SECONDARY) == std::vector<Control>{GamepadButton::NORTH});
    CHECK(row_text(set, row_named("Weapon panel"), ControlDevice::KEYBOARD) == "None");

    REQUIRE(bind_row(set, row_named("Pick and aim at"), ControlDevice::KEYBOARD, Key::E));
    CHECK(controls_of(set, Action::POINTER_PRIMARY) == std::vector<Control>{Key::E, GamepadButton::RIGHT_SHOULDER});
}

TEST_CASE("the view's row takes a whole stick off the other rows, and a stick's way takes it off the view", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    const std::size_t view = row_named("Move the view");
    // Pushed down, the left stick is the view's, named by its first way.
    REQUIRE(bind_row(set, view, ControlDevice::GAMEPAD, Control::axis(GamepadAxis::LEFT_Y, true)));
    CHECK(controls_of(set, Action::MOVE_VIEW) == std::vector<Control>{Control::axis(GamepadAxis::LEFT_X, true)});
    CHECK(row_text(set, view, ControlDevice::GAMEPAD) == "Left stick");
    CHECK(controls_of(set, Action::WALK_LEFT) == std::vector<Control>{Key::LEFT, GamepadButton::DPAD_LEFT});
    CHECK(controls_of(set, Action::AIM_UP) == std::vector<Control>{Key::UP});
    // The panel's rows give it up too.
    CHECK(controls_of(set, Action::PANEL_LEFT) == std::vector<Control>{GamepadButton::DPAD_LEFT});
    CHECK(controls_of(set, Action::AIM_HOLD) == std::vector<Control>{Key::UP, Key::DOWN});

    // The right stick's way up for the aim, which no view has now.
    REQUIRE(bind_row(set, row_named("Aim up"), ControlDevice::GAMEPAD, Control::axis(GamepadAxis::RIGHT_Y, false)));
    CHECK(controls_of(set, Action::MOVE_VIEW).size() == 1);
    REQUIRE(bind_row(set, row_named("Aim down"), ControlDevice::GAMEPAD, Control::axis(GamepadAxis::LEFT_Y, true)));
    CHECK(set.triggers(Action::MOVE_VIEW).empty());
    CHECK(row_text(set, view, ControlDevice::GAMEPAD) == "None");
}

TEST_CASE("a controls row names its keys and buttons as the page shows them", "[app]") {
    CHECK(control_label(Key::SPACE) == "Space");
    CHECK(control_label(Key::LEFT_SHIFT) == "Left Shift");
    CHECK(control_label(Key::KP_5) == "Keypad 5");
    CHECK(control_label(Key::KP_DIVIDE) == "Keypad /");
    CHECK(control_label(Key::DIGIT_1) == "1");
    CHECK(control_label(Key::CAPS_LOCK) == "Caps Lock");
    CHECK(control_label(Key::A) == "A");
    CHECK(control_label(MouseButton::MIDDLE) == "Middle mouse button");
    CHECK(control_label(GamepadButton::DPAD_UP) == "D-pad up");
    CHECK(control_label(GamepadButton::LEFT_STICK) == "Left stick click");
    CHECK(control_label(Control::axis(GamepadAxis::LEFT_X, false)) == "Left stick left");
    CHECK(control_label(Control::axis(GamepadAxis::LEFT_Y, true)) == "Left stick down");
    CHECK(control_label(Control::axis(GamepadAxis::RIGHT_TRIGGER, true)) == "RT");
}

TEST_CASE("a replay's row takes a key the match keeps for its weapons, and the match's rows still don't", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    REQUIRE(bind_row(set, row_named("Speed 1x"), ControlDevice::KEYBOARD, Key::K));
    REQUIRE(bind_row(set, row_named("Speed 2x"), ControlDevice::KEYBOARD, Key::DIGIT_1));
    CHECK(controls_of(set, Action::REPLAY_SPEED_1) == std::vector<Control>{Key::K});
    CHECK(controls_of(set, Action::REPLAY_SPEED_3) == std::vector<Control>{Key::DIGIT_1});
    REQUIRE(bind_row(set, row_named("Pause and step"), ControlDevice::KEYBOARD, Key::F1));
    CHECK(controls_of(set, Action::FRAME_STEP) == std::vector<Control>{Key::F1});
    CHECK_FALSE(bind_row(set, row_named("Jump"), ControlDevice::KEYBOARD, Key::DIGIT_2));
}

TEST_CASE("a replay's row is the match's part: its key comes off the match's rows, and theirs off it", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    REQUIRE(bind_row(set, row_named("Mark the frame"), ControlDevice::KEYBOARD, Key::SPACE));
    CHECK(controls_of(set, Action::MARK_FRAME) == std::vector<Control>{Key::SPACE});
    CHECK(controls_of(set, Action::FIRE) == std::vector<Control>{GamepadButton::SOUTH});
    CHECK(controls_of(set, Action::SKIP_REPLAY) == std::vector<Control>{GamepadButton::SOUTH});
    REQUIRE(bind_row(set, row_named("Instant replay"), ControlDevice::KEYBOARD, Key::S));
    CHECK(set.triggers(Action::FRAME_STEP).empty());
    REQUIRE(bind_row(set, row_named("Speed 4x"), ControlDevice::GAMEPAD, GamepadButton::NORTH));
    CHECK(controls_of(set, Action::REPLAY_SPEED_5).back() == Control(GamepadButton::NORTH));
    CHECK(std::ranges::none_of(set.triggers(Action::POINTER_SECONDARY), [](const Trigger& trigger) {
        return trigger.control == Control(GamepadButton::NORTH);
    }));
}

TEST_CASE("the chat's rows keep the modifiers held with a key, among themselves", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    REQUIRE(bind_row(set, row_named("Show chat history"), ControlDevice::KEYBOARD, Key::H,
                     {.shift = false, .ctrl = true, .alt = false}));
    CHECK(set.triggers(Action::CHAT_HISTORY_OPEN).front() ==
          Trigger{.control = Key::H, .shift = Modifier::UP, .ctrl = Modifier::DOWN, .alt = Modifier::UP});
    CHECK(row_text(set, row_named("Show chat history"), ControlDevice::KEYBOARD) == "Ctrl+H");
    REQUIRE(bind_row(set, row_named("Open the chat line"), ControlDevice::KEYBOARD, Key::Y));
    CHECK(set.triggers(Action::OPEN_CHAT).front() ==
          Trigger{.control = Key::Y, .shift = Modifier::UP, .ctrl = Modifier::UP, .alt = Modifier::UP});

    // Ctrl+Up shows fewer lines, and Up aims up still, as in WA.
    REQUIRE(bind_row(set, row_named("Fewer chat lines"), ControlDevice::KEYBOARD, Key::UP,
                     {.shift = false, .ctrl = true, .alt = false}));
    CHECK(controls_of(set, Action::AIM_UP).front() == Control(Key::UP));
    // A chat row's key comes off another chat row only.
    REQUIRE(bind_row(set, row_named("More chat lines"), ControlDevice::KEYBOARD, Key::UP,
                     {.shift = false, .ctrl = true, .alt = false}));
    CHECK(controls_of(set, Action::CHAT_MORE_LINES).front() == Control(Key::UP));
    CHECK(std::ranges::none_of(set.triggers(Action::CHAT_FEWER_LINES), [](const Trigger& trigger) {
        return wh::app::device_of(trigger.control) == ControlDevice::KEYBOARD;
    }));
    // A weapon's key is the match's still.
    CHECK_FALSE(bind_row(set, row_named("Close the chat line"), ControlDevice::KEYBOARD, Key::F1));
    CHECK(wh::app::keeps_modifiers(control_rows()[row_named("Close the chat line")]));
    CHECK(wh::app::keeps_modifiers(control_rows()[row_named("Energy bars")]));
    CHECK_FALSE(wh::app::keeps_modifiers(control_rows()[row_named("Speed 1x")]));
}

TEST_CASE("the key that opens the chat line is the match's: it comes off the match's rows, and theirs off it",
          "[app]") {
    BindingSet set = wh::controls::default_bindings();
    // A key that opened the line would do nothing else in its frame.
    REQUIRE(bind_row(set, row_named("Open the chat line"), ControlDevice::KEYBOARD, Key::INSERT));
    CHECK(controls_of(set, Action::OPEN_CHAT).front() == Control(Key::INSERT));
    CHECK(set.triggers(Action::CYCLE_BACKGROUND).empty());
    REQUIRE(bind_row(set, row_named("Jump"), ControlDevice::KEYBOARD, Key::INSERT));
    CHECK(set.triggers(Action::OPEN_CHAT).empty());
    // It may type: the line isn't open yet.
    CHECK(bind_row(set, row_named("Open the chat line"), ControlDevice::KEYBOARD, Key::Y));
    CHECK(controls_of(set, Action::OPEN_CHAT).front() == Control(Key::Y));
}

TEST_CASE("a chat row read while the line is open refuses the keys the line types and edits with", "[app]") {
    const BindingSet defaults = wh::controls::default_bindings();
    BindingSet set = defaults;
    const std::size_t close = row_named("Close the chat line");
    // A letter, with Shift too, Space, a mark and the keypad's digits type.
    CHECK_FALSE(bind_row(set, close, ControlDevice::KEYBOARD, Key::Q));
    CHECK_FALSE(bind_row(set, close, ControlDevice::KEYBOARD, Key::Q, {.shift = true, .ctrl = false, .alt = false}));
    CHECK_FALSE(bind_row(set, close, ControlDevice::KEYBOARD, Key::SPACE));
    CHECK_FALSE(bind_row(set, close, ControlDevice::KEYBOARD, Key::COMMA));
    CHECK_FALSE(bind_row(set, close, ControlDevice::KEYBOARD, Key::KP_5));
    // The ISO key left of Z, \ or < on a Polish, German or British keyboard.
    CHECK_FALSE(bind_row(set, close, ControlDevice::KEYBOARD, Key::NON_US_BACKSLASH));
    // Ctrl and Alt together are Windows' AltGr: Ctrl+Alt+A types ą.
    CHECK_FALSE(bind_row(set, close, ControlDevice::KEYBOARD, Key::A, {.shift = false, .ctrl = true, .alt = true}));
    // Held with Ctrl a digit types nothing, but a weapon's setting keeps it.
    CHECK_FALSE(bind_row(set, row_named("More chat lines"), ControlDevice::KEYBOARD, Key::DIGIT_4,
                         {.shift = false, .ctrl = true, .alt = false}));
    CHECK_FALSE(bind_row(set, row_named("More chat lines"), ControlDevice::KEYBOARD, Key::DIGIT_4));
    // The line's editing keys, its F-keys and the Ctrl they're held with.
    CHECK_FALSE(bind_row(set, close, ControlDevice::KEYBOARD, Key::HOME));
    CHECK_FALSE(bind_row(set, close, ControlDevice::KEYBOARD, Key::LEFT));
    CHECK_FALSE(
        bind_row(set, close, ControlDevice::KEYBOARD, Key::BACKSPACE, {.shift = false, .ctrl = true, .alt = false}));
    CHECK_FALSE(bind_row(set, row_named("Hide chat history"), ControlDevice::KEYBOARD, Key::F12));
    CHECK_FALSE(bind_row(set, close, ControlDevice::KEYBOARD, Key::LEFT_CTRL));
    CHECK(set == defaults);

    // With Ctrl or Alt a letter types nothing; Enter and a mouse button don't.
    CHECK(bind_row(set, close, ControlDevice::KEYBOARD, Key::Q, {.shift = false, .ctrl = true, .alt = false}));
    CHECK(row_text(set, close, ControlDevice::KEYBOARD) == "Ctrl+Q");
    CHECK(bind_row(set, close, ControlDevice::KEYBOARD, Key::W, {.shift = false, .ctrl = false, .alt = true}));
    CHECK(bind_row(set, close, ControlDevice::KEYBOARD, Key::KP_ENTER));
    CHECK(bind_row(set, close, ControlDevice::KEYBOARD, MouseButton::BACK));

    // WA's own keys for them are taken.
    set = defaults;
    CHECK(bind_row(set, close, ControlDevice::KEYBOARD, Key::PAGE_UP));
    const wh::app::HeldModifiers ctrl{.shift = false, .ctrl = true, .alt = false};
    CHECK(bind_row(set, row_named("Show chat history"), ControlDevice::KEYBOARD, Key::PAGE_DOWN, ctrl));
    CHECK(bind_row(set, row_named("Hide chat history"), ControlDevice::KEYBOARD, Key::PAGE_UP, ctrl));
    CHECK(bind_row(set, row_named("More chat lines"), ControlDevice::KEYBOARD, Key::DOWN, ctrl));
    CHECK(bind_row(set, row_named("Fewer chat lines"), ControlDevice::KEYBOARD, Key::UP, ctrl));
}

TEST_CASE("a controls row says which controls it has, as a match reads them, and the view's row its stick", "[app]") {
    const BindingSet set = wh::controls::default_bindings();
    CHECK(row_has(set, row_named("Keep facing"), ControlDevice::KEYBOARD, Key::RIGHT_SHIFT));
    CHECK(row_has(set, row_named("Jump"), ControlDevice::KEYBOARD, Key::KP_ENTER));
    CHECK(row_has(set, row_named("Pick and aim at"), ControlDevice::KEYBOARD, MouseButton::LEFT));
    CHECK_FALSE(row_has(set, row_named("Jump"), ControlDevice::KEYBOARD, Key::SPACE));
    // Left Shift alone is Right Shift too, as one in a match.
    BindingSet left_shift = set;
    REQUIRE(bind_row(left_shift, row_named("Keep facing"), ControlDevice::KEYBOARD, Key::LEFT_SHIFT));
    REQUIRE(controls_of(left_shift, Action::LOCK_FACING).front() == Control(Key::LEFT_SHIFT));
    CHECK(row_has(left_shift, row_named("Keep facing"), ControlDevice::KEYBOARD, Key::RIGHT_SHIFT));
    // The other column's are not the row's for this one.
    CHECK_FALSE(row_has(set, row_named("Jump"), ControlDevice::KEYBOARD, GamepadButton::EAST));
    CHECK(row_has(set, row_named("Jump"), ControlDevice::GAMEPAD, GamepadButton::EAST));
    const std::size_t view = row_named("Move the view");
    CHECK(row_has(set, view, ControlDevice::GAMEPAD, Control::axis(GamepadAxis::RIGHT_Y, false)));
    CHECK_FALSE(row_has(set, view, ControlDevice::GAMEPAD, Control::axis(GamepadAxis::LEFT_X, true)));
    CHECK_FALSE(row_has(set, view, ControlDevice::GAMEPAD, GamepadButton::SOUTH));
    CHECK_FALSE(row_has(set, view, ControlDevice::KEYBOARD, Key::A));
    CHECK_FALSE(row_has(set, control_rows().size(), ControlDevice::KEYBOARD, Key::A));
}

TEST_CASE("a screen row's key keeps the Shift, Ctrl and Alt held with it, and another row's doesn't", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    REQUIRE(bind_row(set, row_named("Energy bars"), ControlDevice::KEYBOARD, Key::F,
                     wh::app::HeldModifiers{.shift = true, .ctrl = true}));
    CHECK(set.triggers(Action::TOGGLE_ENERGY_BARS).front() ==
          Trigger{.control = Key::F, .shift = Modifier::DOWN, .ctrl = Modifier::DOWN, .alt = Modifier::UP});
    CHECK(row_text(set, row_named("Energy bars"), ControlDevice::KEYBOARD) == "Ctrl+Shift+F");

    // A key alone needs all three let go.
    REQUIRE(bind_row(set, row_named("Detail level"), ControlDevice::KEYBOARD, Key::G));
    CHECK(set.triggers(Action::CYCLE_BACKGROUND).front() ==
          Trigger{.control = Key::G, .shift = Modifier::UP, .ctrl = Modifier::UP, .alt = Modifier::UP});
    CHECK(row_text(set, row_named("Detail level"), ControlDevice::KEYBOARD) == "G");

    // A modifier itself, a mouse button and a gamepad's button need none.
    REQUIRE(bind_row(set, row_named("Worm tags"), ControlDevice::KEYBOARD, Key::RIGHT_ALT,
                     wh::app::HeldModifiers{.alt = true}));
    CHECK(set.triggers(Action::CYCLE_WORM_LABELS).front() == Trigger{.control = Key::RIGHT_ALT});
    REQUIRE(bind_row(set, row_named("See-through tags"), ControlDevice::KEYBOARD, MouseButton::BACK,
                     wh::app::HeldModifiers{.shift = true}));
    CHECK(set.triggers(Action::TOGGLE_TRANSPARENT_LABELS).front() == Trigger{.control = MouseButton::BACK});
    REQUIRE(bind_row(set, row_named("Precise clocks"), ControlDevice::GAMEPAD, GamepadButton::BACK,
                     wh::app::HeldModifiers{.shift = true}));
    CHECK(controls_of(set, Action::TOGGLE_PRECISE_CLOCKS).back() == Control(GamepadButton::BACK));
    CHECK(set.triggers(Action::TOGGLE_PRECISE_CLOCKS).back() == Trigger{.control = GamepadButton::BACK});

    // The match's rows take the key alone, whatever is held.
    REQUIRE(
        bind_row(set, row_named("Backflip"), ControlDevice::KEYBOARD, Key::H, wh::app::HeldModifiers{.shift = true}));
    CHECK(set.triggers(Action::BACKFLIP).front() == Trigger{.control = Key::H});
}

TEST_CASE("a screen row's key comes off the rows a match would fire with it, but not off Delete's other screen rows",
          "[app]") {
    BindingSet set = wh::controls::default_bindings();
    // Delete with Shift held: Energy bars has it already, and Worm tags,
    // See-through tags and Precise clocks need Shift or Alt otherwise.
    REQUIRE(bind_row(set, row_named("Detail level"), ControlDevice::KEYBOARD, Key::DELETE_FORWARD,
                     wh::app::HeldModifiers{.shift = true}));
    CHECK(row_text(set, row_named("Detail level"), ControlDevice::KEYBOARD) == "Shift+Delete");
    CHECK(row_text(set, row_named("Energy bars"), ControlDevice::KEYBOARD) == "None");
    CHECK(row_text(set, row_named("Worm tags"), ControlDevice::KEYBOARD) == "Delete");
    CHECK(row_text(set, row_named("See-through tags"), ControlDevice::KEYBOARD) == "Alt+Delete");
    CHECK(row_text(set, row_named("Precise clocks"), ControlDevice::KEYBOARD) == "Shift+Alt+Delete");

    // Fire's Space fires with Shift held too: it gives it up.
    REQUIRE(bind_row(set, row_named("Energy bars"), ControlDevice::KEYBOARD, Key::SPACE,
                     wh::app::HeldModifiers{.shift = true}));
    CHECK(row_text(set, row_named("Fire"), ControlDevice::KEYBOARD) == "None");

    // And a match's row takes Delete off every screen row, as it fires with
    // any of them held.
    REQUIRE(bind_row(set, row_named("Jump"), ControlDevice::KEYBOARD, Key::DELETE_FORWARD));
    for (const std::string_view row : {"Detail level", "Worm tags", "See-through tags", "Precise clocks"}) {
        CAPTURE(row);
        CHECK(row_text(set, row_named(row), ControlDevice::KEYBOARD) == "None");
    }

    // G alone and Ctrl+G are two keys too.
    REQUIRE(bind_row(set, row_named("Worm tags"), ControlDevice::KEYBOARD, Key::G));
    REQUIRE(
        bind_row(set, row_named("Energy bars"), ControlDevice::KEYBOARD, Key::G, wh::app::HeldModifiers{.ctrl = true}));
    CHECK(row_text(set, row_named("Worm tags"), ControlDevice::KEYBOARD) == "G");
    CHECK(row_text(set, row_named("Energy bars"), ControlDevice::KEYBOARD) == "Ctrl+G");

    // Insert, which the match keeps for nothing else now, is Fire's to take.
    REQUIRE(bind_row(set, row_named("Fire"), ControlDevice::KEYBOARD, Key::INSERT));
    CHECK(row_text(set, row_named("Fire"), ControlDevice::KEYBOARD) == "Insert");
}

TEST_CASE("a screen row has a key as a match fires it, with what is held", "[app]") {
    const BindingSet set = wh::controls::default_bindings();
    const std::size_t energy_bars = row_named("Energy bars");
    CHECK(
        row_has(set, energy_bars, ControlDevice::KEYBOARD, Key::DELETE_FORWARD, wh::app::HeldModifiers{.shift = true}));
    // WA's Shift+Delete leaves Ctrl as it is.
    CHECK(row_has(set, energy_bars, ControlDevice::KEYBOARD, Key::DELETE_FORWARD,
                  wh::app::HeldModifiers{.shift = true, .ctrl = true}));
    CHECK_FALSE(row_has(set, energy_bars, ControlDevice::KEYBOARD, Key::DELETE_FORWARD));
    CHECK_FALSE(row_has(set, energy_bars, ControlDevice::KEYBOARD, Key::DELETE_FORWARD,
                        wh::app::HeldModifiers{.shift = true, .alt = true}));
    // Insert goes with anything held.
    CHECK(row_has(set, row_named("Detail level"), ControlDevice::KEYBOARD, Key::INSERT,
                  wh::app::HeldModifiers{.alt = true}));
    // The match's rows go by the key alone.
    CHECK(row_has(set, row_named("Fire"), ControlDevice::KEYBOARD, Key::SPACE, wh::app::HeldModifiers{.ctrl = true}));
}

TEST_CASE("Shift, Ctrl and Alt are the modifiers, left and right", "[app]") {
    for (const Key key :
         {Key::LEFT_SHIFT, Key::RIGHT_SHIFT, Key::LEFT_CTRL, Key::RIGHT_CTRL, Key::LEFT_ALT, Key::RIGHT_ALT}) {
        CHECK(wh::app::is_modifier(key));
    }

    CHECK_FALSE(wh::app::is_modifier(Key::LEFT_GUI));
    CHECK_FALSE(wh::app::is_modifier(Key::A));
    CHECK_FALSE(wh::app::is_modifier(MouseButton::LEFT));
    CHECK_FALSE(wh::app::is_modifier(GamepadButton::SOUTH));
}

TEST_CASE("a screen row refuses a key a match keeps only held as the match keeps it", "[app]") {
    BindingSet set = wh::controls::default_bindings();
    // A weapon's F1 with Shift held, as a bindings file may set it.
    set.bind(Action::WEAPON_GROUP_1, {{.control = Key::F1, .shift = Modifier::DOWN}});
    const std::size_t detail = row_named("Detail level");
    CHECK_FALSE(bind_row(set, detail, ControlDevice::KEYBOARD, Key::F1, wh::app::HeldModifiers{.shift = true}));
    CHECK(bind_row(set, detail, ControlDevice::KEYBOARD, Key::F1));
    CHECK(row_text(set, detail, ControlDevice::KEYBOARD) == "F1");
}
