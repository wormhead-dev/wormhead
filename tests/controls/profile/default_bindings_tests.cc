// SPDX-License-Identifier: GPL-3.0-or-later
// The bindings a new player starts with: WA.exe's keys first, a game
// controller after them.
#include <wh/controls/profile/default_bindings.hh>
#include <wh/controls/profile/wa_bindings.hh>

#include <support/input_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

using namespace wh::controls;
using wh::controls::testing::InputMatch;

TEST_CASE("the defaults keep WA.exe's keys first, in its order, for every action") {
    const BindingSet defaults = default_bindings();
    const BindingSet wa = wa_bindings();

    for (std::size_t index = 0; index < ACTION_COUNT; ++index) {
        const auto action = static_cast<Action>(index);
        const std::span<const Trigger> keys = wa.triggers(action);
        const std::span<const Trigger> all = defaults.triggers(action);
        REQUIRE(all.size() >= keys.size());
        CHECK(std::ranges::equal(all.first(keys.size()), keys));

        // What follows is the mouse's and the gamepad's.
        CHECK(std::ranges::none_of(all.subspan(keys.size()),
                                   [](const Trigger& trigger) { return trigger.control.is_key(); }));
    }
}

TEST_CASE("a gamepad's buttons, sticks and triggers drive the actions") {
    Devices devices;
    devices.set_window({.shortcuts = false});
    ActionReader reader(EdgeModel::WA, default_bindings());
    static_cast<void>(devices.apply(GamepadButtonEvent{.button = GamepadButton::SOUTH, .down = true}));
    CHECK(reader.held(devices, Action::FIRE));
    CHECK(reader.held(devices, Action::SKIP_REPLAY));
    static_cast<void>(devices.apply(GamepadButtonEvent{.button = GamepadButton::SOUTH, .down = false}));
    CHECK_FALSE(reader.held(devices, Action::FIRE));
    static_cast<void>(devices.apply(GamepadButtonEvent{.button = GamepadButton::RIGHT_SHOULDER, .down = true}));
    CHECK_FALSE(reader.held(devices, Action::FIRE));
    CHECK(reader.held(devices, Action::POINTER_PRIMARY));
    static_cast<void>(devices.apply(GamepadAxisEvent{.axis = GamepadAxis::LEFT_X, .value = -30000}));
    CHECK(reader.held(devices, Action::WALK_LEFT));
    CHECK_FALSE(reader.held(devices, Action::WALK_RIGHT));
    static_cast<void>(devices.apply(GamepadAxisEvent{.axis = GamepadAxis::LEFT_Y, .value = 30000}));
    CHECK(reader.held(devices, Action::AIM_DOWN));
    // The aim held still while it is aimed, as WA.exe's Up and Down hold it.
    CHECK(reader.held(devices, Action::AIM_HOLD));
    static_cast<void>(devices.apply(GamepadButtonEvent{.button = GamepadButton::START, .down = true}));
    CHECK(reader.pressed(devices, Action::PAUSE_MENU));
    static_cast<void>(devices.apply(GamepadButtonEvent{.button = GamepadButton::EAST, .down = true}));
    CHECK(reader.held(devices, Action::JUMP));
    CHECK(reader.held(devices, Action::MENU_BACK));
    static_cast<void>(devices.apply(GamepadButtonEvent{.button = GamepadButton::NORTH, .down = true}));
    CHECK(reader.held(devices, Action::POINTER_SECONDARY));
    static_cast<void>(devices.apply(GamepadButtonEvent{.button = GamepadButton::LEFT_SHOULDER, .down = true}));
    CHECK(reader.held(devices, Action::NEXT_WORM));
    static_cast<void>(devices.apply(GamepadButtonEvent{.button = GamepadButton::DPAD_UP, .down = true}));
    CHECK(reader.held(devices, Action::WEAPON_SETTING_NEXT));
    CHECK_FALSE(reader.held(devices, Action::AIM_UP));
    static_cast<void>(devices.apply(GamepadButtonEvent{.button = GamepadButton::DPAD_DOWN, .down = true}));
    CHECK(reader.held(devices, Action::BOUNCE_TOGGLE));
}

TEST_CASE("the defaults leave a gamepad's triggers and right stick to the front end's view") {
    const BindingSet defaults = default_bindings();
    for (const GamepadAxis trigger : {GamepadAxis::LEFT_TRIGGER, GamepadAxis::RIGHT_TRIGGER}) {
        for (const Context context : {Context::MATCH, Context::PANEL}) {
            CHECK_FALSE(defaults.binds(context, Control::axis(trigger, true)));
        }
    }

    REQUIRE(defaults.triggers(Action::ZOOM_IN).size() == 1);
    CHECK(defaults.triggers(Action::ZOOM_IN).front().control == Control::axis(GamepadAxis::RIGHT_TRIGGER, true));
    REQUIRE(defaults.triggers(Action::ZOOM_OUT).size() == 1);
    CHECK(defaults.triggers(Action::ZOOM_OUT).front().control == Control::axis(GamepadAxis::LEFT_TRIGGER, true));
    REQUIRE(defaults.triggers(Action::MOVE_VIEW).size() == 1);
    CHECK(defaults.triggers(Action::MOVE_VIEW).front().control == Control::axis(GamepadAxis::RIGHT_X, true));
}

TEST_CASE("a front end's own panel's buttons: the D-pad and the stick, SOUTH and EAST, and no key") {
    const BindingSet defaults = default_bindings();
    CHECK_FALSE(defaults.binds(Context::PANEL, Key::LEFT));
    CHECK(defaults.binds(Context::PANEL, GamepadButton::DPAD_DOWN));
    CHECK(defaults.triggers(Action::PANEL_PICK).front().control == Control(GamepadButton::SOUTH));
    CHECK(defaults.triggers(Action::PANEL_CLOSE).front().control == Control(GamepadButton::EAST));
    CHECK(defaults.triggers(Action::PANEL_UP).size() == 2);
    CHECK(defaults.triggers(Action::PANEL_RIGHT).size() == 2);
    CHECK(defaults.binds(Context::PANEL, Control::axis(GamepadAxis::LEFT_Y, true)));
}

TEST_CASE("WA.exe's keys leave wh-controls's own actions unbound, and the defaults bind them to the gamepad") {
    const BindingSet wa = wa_bindings();
    const BindingSet defaults = default_bindings();

    for (std::size_t index = std::to_underlying(Action::POINTER_PRIMARY); index < ACTION_COUNT; ++index) {
        const auto action = static_cast<Action>(index);
        CAPTURE(action_name(action));
        CHECK(wa.triggers(action).empty());
        CHECK_FALSE(defaults.triggers(action).empty());
    }
}

TEST_CASE("the defaults make the gamepad's north button and right shoulder the pointer's buttons") {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    const Pointer& pointer = match.input.pointer();
    REQUIRE(pointer.controls(PointerButton::PRIMARY).size() == 2);
    CHECK(pointer.controls(PointerButton::PRIMARY)[0] == Control(MouseButton::LEFT));
    CHECK(pointer.controls(PointerButton::PRIMARY)[1] == Control(GamepadButton::RIGHT_SHOULDER));
    CHECK(pointer.controls(PointerButton::SECONDARY)[1] == Control(GamepadButton::NORTH));
    static_cast<void>(match.devices.apply(GamepadButtonEvent{.button = GamepadButton::NORTH, .down = true}));
    CHECK(pointer.held(match.devices, PointerButton::SECONDARY));
    // WA.exe's keys keep the mouse's buttons alone.
    MatchInput wa_input(ActionReader(EdgeModel::WA, wa_bindings()));
    CHECK(wa_input.pointer().controls(PointerButton::PRIMARY).size() == 1);
}

TEST_CASE("the mouse's buttons bound, the pointer's buttons are where the bindings put them") {
    BindingSet bindings = default_bindings();
    bindings.bind(Action::POINTER_PRIMARY, {{.control = Key::Q}});
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, bindings));
    // WA's mouse first, until the front end binds it.
    CHECK(std::ranges::equal(match.input.pointer().controls(PointerButton::PRIMARY),
                             std::vector<Control>{MouseButton::LEFT, Key::Q}));
    match.input.set_mouse_bound(true);
    const Pointer& pointer = match.input.pointer();
    CHECK(std::ranges::equal(pointer.controls(PointerButton::PRIMARY), std::vector<Control>{Key::Q}));
    CHECK(std::ranges::equal(pointer.controls(PointerButton::SECONDARY),
                             std::vector<Control>{MouseButton::RIGHT, GamepadButton::NORTH}));
    CHECK(std::ranges::equal(pointer.controls(PointerButton::TERTIARY), std::vector<Control>{MouseButton::MIDDLE}));
    static_cast<void>(match.devices.apply(PointerButtonEvent{.button = MouseButton::LEFT, .down = true}));
    CHECK_FALSE(pointer.held(match.devices, PointerButton::PRIMARY));
    static_cast<void>(match.devices.apply(KeyEvent{.key = Key::Q, .down = true}));
    CHECK(pointer.held(match.devices, PointerButton::PRIMARY));
    // And the bindings changed, too.
    bindings.bind(Action::POINTER_TERTIARY, {});
    match.input.set_bindings(bindings);
    CHECK(match.input.pointer().controls(PointerButton::TERTIARY).empty());
    match.input.set_mouse_bound(false);
    CHECK(std::ranges::equal(match.input.pointer().controls(PointerButton::TERTIARY),
                             std::vector<Control>{MouseButton::MIDDLE}));
}

TEST_CASE("a gamepad walks the turn's worm as the arrow keys do") {
    InputMatch match;
    match.input = MatchInput(ActionReader(EdgeModel::WA, default_bindings()));
    match.start_turn();
    static_cast<void>(match.devices.apply(GamepadButtonEvent{.button = GamepadButton::DPAD_LEFT, .down = true}));
    CHECK(match.produce_ids() == std::vector{wh::sim::MessageId::WALK_LEFT});
    static_cast<void>(match.devices.apply(GamepadButtonEvent{.button = GamepadButton::DPAD_LEFT, .down = false}));
    static_cast<void>(match.devices.apply(GamepadButtonEvent{.button = GamepadButton::EAST, .down = true}));
    CHECK(match.produce_ids() == std::vector{wh::sim::MessageId::JUMP});
}
