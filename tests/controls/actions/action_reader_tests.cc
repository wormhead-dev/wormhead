// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/action_reader.hh>

#include <catch2/catch_test_macros.hpp>

#include <utility>

using namespace wh::controls;

namespace {

void press(Devices& devices, Key key) { devices.apply(KeyEvent{.key = key, .down = true}); }

void lift(Devices& devices, Key key) { devices.apply(KeyEvent{.key = key, .down = false}); }

// Left walks, chooses a direction and the girder's shape, as in WA.exe.
BindingSet left_shared() {
    BindingSet set;
    set.bind(Action::WALK_LEFT, {{Key::LEFT}});
    set.bind(Action::DIRECTION_LEFT, {{Key::LEFT}});
    set.bind(Action::SHAPE_PREVIOUS, {{Key::LEFT}});
    return set;
}

}  // namespace

TEST_CASE("an unbound action, or one outside the enumeration, never fires") {
    Devices devices;
    press(devices, Key::SPACE);
    ActionReader reader(EdgeModel::WA);
    CHECK_FALSE(reader.held(devices, Action::FIRE));
    BindingSet set;
    set.bind(Action::FIRE, {{Key::SPACE}});
    reader.set_bindings(std::move(set));
    CHECK(reader.held(devices, Action::FIRE));
    const auto outside = static_cast<Action>(ACTION_COUNT);
    CHECK_FALSE(reader.held(devices, outside));
    CHECK_FALSE(reader.locked(outside));
    CHECK(reader.model() == EdgeModel::WA);
    CHECK(reader.bindings().triggers(Action::FIRE).size() == 1);
}

TEST_CASE("WA's model: one press is taken for every action on its key") {
    Devices devices;
    ActionReader reader(EdgeModel::WA, left_shared());
    press(devices, Key::LEFT);
    CHECK(reader.held(devices, Action::WALK_LEFT));
    CHECK(reader.pressed_once(devices, Action::DIRECTION_LEFT));
    // The press is taken: WALK_LEFT is no longer held, the shape sees nothing.
    CHECK_FALSE(reader.held(devices, Action::WALK_LEFT));
    CHECK_FALSE(reader.pressed(devices, Action::SHAPE_PREVIOUS));
    CHECK(reader.taken(devices, Action::WALK_LEFT));
    // An auto-repeat gives back only a repeating latch.
    press(devices, Key::LEFT);
    CHECK_FALSE(reader.pressed(devices, Action::SHAPE_PREVIOUS));
    lift(devices, Key::LEFT);
    CHECK_FALSE(reader.taken(devices, Action::WALK_LEFT));
    press(devices, Key::LEFT);
    CHECK(reader.pressed(devices, Action::SHAPE_PREVIOUS));
    CHECK_FALSE(reader.pressed(devices, Action::SHAPE_PREVIOUS));
    press(devices, Key::LEFT);
    CHECK(reader.pressed(devices, Action::SHAPE_PREVIOUS));
}

TEST_CASE("the per-action model: each action keeps its own edges") {
    Devices devices;
    ActionReader reader(EdgeModel::PER_ACTION, left_shared());
    CHECK_FALSE(reader.held(devices, Action::WALK_LEFT));
    CHECK_FALSE(reader.pressed(devices, Action::WALK_LEFT));
    press(devices, Key::LEFT);
    CHECK_FALSE(reader.taken(devices, Action::DIRECTION_LEFT));
    CHECK(reader.pressed_once(devices, Action::DIRECTION_LEFT));
    CHECK(reader.taken(devices, Action::DIRECTION_LEFT));
    CHECK(reader.held(devices, Action::WALK_LEFT));
    CHECK(reader.pressed(devices, Action::SHAPE_PREVIOUS));
    CHECK_FALSE(reader.pressed(devices, Action::SHAPE_PREVIOUS));
    CHECK_FALSE(reader.pressed_once(devices, Action::DIRECTION_LEFT));
    // An auto-repeat is a new stroke, not a new press.
    press(devices, Key::LEFT);
    CHECK(reader.pressed(devices, Action::SHAPE_PREVIOUS));
    CHECK_FALSE(reader.pressed_once(devices, Action::DIRECTION_LEFT));
    lift(devices, Key::LEFT);
    press(devices, Key::LEFT);
    CHECK(reader.pressed_once(devices, Action::DIRECTION_LEFT));
}

TEST_CASE("a trigger's modifiers gate it before it is tested") {
    BindingSet set;
    set.bind(Action::TEXT_PASTE, {{.control = Key::INSERT, .shift = Modifier::DOWN, .ctrl = Modifier::UP},
                                  {.control = Key::V, .ctrl = Modifier::DOWN, .alt = Modifier::UP}});

    for (const EdgeModel model : {EdgeModel::WA, EdgeModel::PER_ACTION}) {
        Devices devices;
        ActionReader reader(model, set);
        press(devices, Key::INSERT);
        CHECK_FALSE(reader.pressed_once(devices, Action::TEXT_PASTE));
        press(devices, Key::RIGHT_SHIFT);
        CHECK(reader.pressed_once(devices, Action::TEXT_PASTE));
        press(devices, Key::V);
        press(devices, Key::LEFT_CTRL);
        CHECK(reader.pressed_once(devices, Action::TEXT_PASTE));
        press(devices, Key::RIGHT_ALT);
        lift(devices, Key::V);
        press(devices, Key::V);
        CHECK_FALSE(reader.pressed_once(devices, Action::TEXT_PASTE));
    }
}

TEST_CASE("WA's model reads the shared slot for a modifier, the other either key") {
    BindingSet set;
    set.bind(Action::TOGGLE_ENERGY_BARS, {{.control = Key::DELETE_FORWARD, .shift = Modifier::DOWN}});
    Devices devices;
    press(devices, Key::LEFT_SHIFT);
    press(devices, Key::RIGHT_SHIFT);
    lift(devices, Key::LEFT_SHIFT);
    press(devices, Key::DELETE_FORWARD);
    ActionReader wa(EdgeModel::WA, set);
    CHECK_FALSE(wa.held(devices, Action::TOGGLE_ENERGY_BARS));
    ActionReader modern(EdgeModel::PER_ACTION, set);
    CHECK(modern.held(devices, Action::TOGGLE_ENERGY_BARS));
}

TEST_CASE("a lock: Ctrl and its key lock it, the key alone unlocks it") {
    BindingSet set;
    set.bind(Action::CAMERA_LOCK, {{Key::HOME}});

    for (const EdgeModel model : {EdgeModel::WA, EdgeModel::PER_ACTION}) {
        Devices devices;
        ActionReader reader(model, set);
        CHECK_FALSE(reader.pressed(devices, Action::CAMERA_LOCK));
        press(devices, Key::RIGHT_CTRL);
        press(devices, Key::HOME);
        CHECK(reader.pressed(devices, Action::CAMERA_LOCK));
        CHECK(reader.locked(Action::CAMERA_LOCK));
        // The lock answers while nothing is pressed.
        CHECK(reader.pressed(devices, Action::CAMERA_LOCK));
        press(devices, Key::HOME);  // auto-repeat
        CHECK(reader.pressed(devices, Action::CAMERA_LOCK));
        lift(devices, Key::HOME);
        lift(devices, Key::RIGHT_CTRL);
        press(devices, Key::HOME);
        CHECK(reader.pressed(devices, Action::CAMERA_LOCK));
        CHECK_FALSE(reader.locked(Action::CAMERA_LOCK));
        CHECK_FALSE(reader.pressed(devices, Action::CAMERA_LOCK));
    }

    Devices devices;
    ActionReader wa(EdgeModel::WA, set);
    press(devices, Key::LEFT_CTRL);
    press(devices, Key::HOME);
    CHECK(wa.pressed(devices, Action::CAMERA_LOCK));
    // WA.exe's latch is ONCE, so the auto-repeat cannot unlock it.
    CHECK(devices.latch(Key::HOME) == Latch::ONCE);
    ActionReader unbound(EdgeModel::WA);
    CHECK_FALSE(unbound.pressed(devices, Action::CAMERA_LOCK));
    // A gate that fails leaves the lock as it is.
    BindingSet gated;
    gated.bind(Action::CAMERA_LOCK, {{.control = Key::HOME, .alt = Modifier::DOWN}});
    wa.set_bindings(gated);
    CHECK(wa.pressed(devices, Action::CAMERA_LOCK));
    CHECK(wa.locked(Action::CAMERA_LOCK));
}

TEST_CASE("Shift+Esc lets both keys go") {
    BindingSet set;
    set.bind(Action::MINIMIZE, {{.control = Key::ESCAPE, .shift = Modifier::DOWN}});
    Devices devices;
    ActionReader reader(EdgeModel::WA, set);
    press(devices, Key::ESCAPE);
    CHECK_FALSE(reader.pressed_once(devices, Action::MINIMIZE));
    press(devices, Key::LEFT_SHIFT);
    CHECK(reader.pressed_once(devices, Action::MINIMIZE));
    CHECK_FALSE(devices.slot_down(Key::ESCAPE));
    CHECK_FALSE(devices.slot_down(Key::LEFT_SHIFT));
    CHECK_FALSE(devices.system_down(Key::LEFT_SHIFT));
    CHECK_FALSE(reader.pressed_once(devices, Action::MINIMIZE));

    BindingSet every;
    every.bind(Action::MINIMIZE,
               {{.control = Key::M, .shift = Modifier::UP, .ctrl = Modifier::DOWN, .alt = Modifier::DOWN}});
    ActionReader other(EdgeModel::PER_ACTION, every);
    press(devices, Key::LEFT_CTRL);
    press(devices, Key::LEFT_ALT);
    lift(devices, Key::LEFT_SHIFT);
    press(devices, Key::M);
    CHECK(other.pressed_once(devices, Action::MINIMIZE));
    CHECK_FALSE(devices.slot_down(Key::LEFT_CTRL));
    CHECK_FALSE(devices.slot_down(Key::LEFT_ALT));
    CHECK(devices.slot_down(Key::LEFT_SHIFT) == false);
    ActionReader unbound(EdgeModel::WA);
    CHECK_FALSE(unbound.pressed_once(devices, Action::MINIMIZE));
}

TEST_CASE("a lock light answers from the platform's report") {
    BindingSet set;
    set.bind(Action::CAMERA_SCROLL_LOCK, {{Key::SCROLL_LOCK}});
    Devices devices;
    ActionReader reader(EdgeModel::WA, set);
    CHECK_FALSE(reader.held(devices, Action::CAMERA_SCROLL_LOCK));
    devices.apply(LockEvent{.key = Key::SCROLL_LOCK, .on = true});
    CHECK(reader.held(devices, Action::CAMERA_SCROLL_LOCK));
    reader.contexts().pop(Context::CAMERA);
    CHECK_FALSE(reader.held(devices, Action::CAMERA_SCROLL_LOCK));
    BindingSet mouse;
    mouse.bind(Action::CAMERA_SCROLL_LOCK, {{MouseButton::LEFT}});
    reader.set_bindings(mouse);
    reader.contexts().push(Context::CAMERA);
    CHECK_FALSE(reader.held(devices, Action::CAMERA_SCROLL_LOCK));
    reader.set_bindings({});
    CHECK_FALSE(reader.held(devices, Action::CAMERA_SCROLL_LOCK));
}

TEST_CASE("an action fires only while its context is live and not captured") {
    BindingSet set;
    set.bind(Action::POSITION_LOCK, {{Key::T}, {GamepadButton::NORTH}});
    ContextStack contexts;
    contexts.push(Context::MATCH);
    contexts.push(Context::CHAT, Capture::KEYBOARD);
    Devices devices;
    ActionReader reader(EdgeModel::WA, set, contexts);
    press(devices, Key::T);
    CHECK_FALSE(reader.pressed_once(devices, Action::POSITION_LOCK));
    // Nothing was taken while the chat had the keyboard.
    CHECK(devices.latch(Key::T) == Latch::NONE);
    devices.apply(GamepadButtonEvent{.button = GamepadButton::NORTH, .down = true});
    CHECK(reader.pressed_once(devices, Action::POSITION_LOCK));
    reader.contexts().pop(Context::CHAT);
    CHECK(reader.pressed_once(devices, Action::POSITION_LOCK));
    const ActionReader& view = reader;
    CHECK(view.contexts().contains(Context::MATCH));
}

TEST_CASE("a context capturing its bound controls takes them from the actions under it, and only them") {
    BindingSet set;
    set.bind(Action::WALK_LEFT, {{Key::LEFT}});
    set.bind(Action::FIRE, {{Key::SPACE}});
    set.bind(Action::PANEL_LEFT, {{Key::LEFT}});
    set.bind(Action::CAMERA_SCROLL_LOCK, {{Key::LEFT}});
    Devices devices;
    ActionReader reader(EdgeModel::WA, set);
    reader.contexts().push(Context::PANEL, Capture::BOUND);
    press(devices, Key::LEFT);
    press(devices, Key::SPACE);
    CHECK_FALSE(reader.held(devices, Action::WALK_LEFT));
    CHECK(reader.held(devices, Action::FIRE));
    CHECK(reader.pressed(devices, Action::PANEL_LEFT));
    // The lock key's light asks the same.
    CHECK_FALSE(reader.held(devices, Action::CAMERA_SCROLL_LOCK));
    reader.contexts().pop(Context::PANEL);
    // Its press was the panel's; pressed again, it walks.
    static_cast<void>(devices.apply(KeyEvent{.key = Key::LEFT, .down = false}));
    press(devices, Key::LEFT);
    CHECK(reader.held(devices, Action::WALK_LEFT));
}

TEST_CASE("a control is taken while it is down and its action's context is not live for it") {
    BindingSet set;
    set.bind(Action::FIRE, {{Key::SPACE}});
    set.bind(Action::PANEL_PICK, {{Key::SPACE}});
    set.bind(Action::WALK_LEFT, {{Key::LEFT}});
    set.bind(Action::CAMERA_SCROLL_LOCK, {{Key::SPACE}});
    for (const EdgeModel model : {EdgeModel::WA, EdgeModel::PER_ACTION}) {
        Devices devices;
        ActionReader reader(model, set);
        reader.contexts().push(Context::PANEL, Capture::BOUND);
        CHECK_FALSE(reader.control_taken(devices, Action::FIRE));
        press(devices, Key::SPACE);
        press(devices, Key::LEFT);
        // The open panel's pick has Space, which the worm's fire shares.
        CHECK(reader.control_taken(devices, Action::FIRE));
        CHECK_FALSE(reader.control_taken(devices, Action::PANEL_PICK));
        CHECK_FALSE(reader.control_taken(devices, Action::WALK_LEFT));
        // Shut, the panel's own actions are not live.
        reader.contexts().pop(Context::PANEL);
        CHECK_FALSE(reader.control_taken(devices, Action::FIRE));
        CHECK(reader.control_taken(devices, Action::PANEL_PICK));
        // A lock's light has a rule of its own, and nothing is outside the
        // enumeration.
        reader.contexts().pop(Context::CAMERA);
        CHECK_FALSE(reader.control_taken(devices, Action::CAMERA_SCROLL_LOCK));
        CHECK_FALSE(reader.control_taken(devices, static_cast<Action>(ACTION_COUNT)));
    }
}

TEST_CASE("new bindings start the per-action edges over") {
    BindingSet set;
    set.bind(Action::JUMP, {{Key::RETURN}});
    Devices devices;
    ActionReader reader(EdgeModel::PER_ACTION, set);
    press(devices, Key::RETURN);
    CHECK(reader.pressed_once(devices, Action::JUMP));
    CHECK_FALSE(reader.pressed_once(devices, Action::JUMP));
    reader.set_bindings(set);
    CHECK(reader.pressed_once(devices, Action::JUMP));
}
