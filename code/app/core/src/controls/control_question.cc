// SPDX-License-Identifier: GPL-3.0-or-later
#include <controls/control_question.hh>

#include <controls/control_rows.hh>

#include <wh/controls/actions/action.hh>
#include <wh/controls/events/key.hh>
#include <wh/controls/events/mouse_button.hh>

#include <algorithm>

namespace wh::app {

namespace {

// The stick's or the trigger's axis `control` is a direction of; none for a
// key or a button.
std::optional<controls::GamepadAxis> axis_of(controls::Control control) {
    if (control.kind() != controls::ControlKind::GAMEPAD_AXIS_NEGATIVE &&
        control.kind() != controls::ControlKind::GAMEPAD_AXIS_POSITIVE) {
        return std::nullopt;
    }

    return static_cast<controls::GamepadAxis>(control.code());
}

// Whether a press while `asked` leaves the row as it was: Escape; the left
// button, which is WA's for picking and aiming, but on Pick and aim at's
// own keys, where it goes back; for the gamepad's column any click.
bool cancels(controls::Control control, const ControlAsked& asked) {
    if (control == controls::Control(controls::MouseButton::LEFT)) {
        const auto rows = control_rows();
        return asked.device == ControlDevice::GAMEPAD || asked.row >= rows.size() ||
               !std::ranges::contains(rows[asked.row].keys, controls::Action::POINTER_PRIMARY);
    }

    return (control.is_key() && control.key() == controls::Key::ESCAPE) ||
           (asked.device == ControlDevice::GAMEPAD && control.kind() == controls::ControlKind::MOUSE_BUTTON);
}

// The modifier `key` is, in `held`.
bool& modifier_of(HeldModifiers& held, controls::Control key) {
    switch (key.key()) {
    case controls::Key::LEFT_SHIFT:
    case controls::Key::RIGHT_SHIFT:
        return held.shift;
    case controls::Key::LEFT_CTRL:
    case controls::Key::RIGHT_CTRL:
        return held.ctrl;
    default:
        return held.alt;
    }
}

void hold(HeldModifiers& held, controls::Control key, bool down) { modifier_of(held, key) = down; }

bool is_held(HeldModifiers held, controls::Control key) { return modifier_of(held, key); }

}  // namespace

ControlAnswer ControlQuestion::answer(std::optional<controls::Control> pressed, controls::BindingSet& bindings) {
    if (!pressed || !asked_) {
        return ControlAnswer::NONE;
    }

    if (const auto axis = axis_of(*pressed)) {
        held_axis_ = axis;
    }

    if (waits_past(*asked_, *pressed)) {
        hold(held_, *pressed, true);
        return ControlAnswer::NONE;
    }

    // A key with them held, even one the row refuses, leaves no modifier
    // alone to let go.
    keyed_ = held_ != HeldModifiers{};
    return bind(*asked_, *pressed, held_, bindings);
}

ControlAnswer ControlQuestion::let_go(std::optional<controls::Control> released, controls::BindingSet& bindings) {
    if (!released || !asked_ || !waits_past(*asked_, *released) || !is_held(held_, *released)) {
        return ControlAnswer::NONE;
    }

    hold(held_, *released, false);
    if (keyed_) {
        keyed_ = held_ != HeldModifiers{};
        return ControlAnswer::NONE;
    }

    return bind(*asked_, *released, {}, bindings);
}

bool ControlQuestion::waits_past(ControlAsked asked, controls::Control pressed) {
    const auto rows = control_rows();
    return asked.device == ControlDevice::KEYBOARD && asked.row < rows.size() && keeps_modifiers(rows[asked.row]) &&
           is_modifier(pressed);
}

ControlAnswer ControlQuestion::bind(ControlAsked asked, controls::Control pressed, HeldModifiers held,
                                    controls::BindingSet& bindings) {
    // What the row has already leaves it as it was too, so a gamepad alone
    // can back out, and a row of two controls keeps both.
    if (cancels(pressed, asked) || row_has(bindings, asked.row, asked.device, pressed, held)) {
        asked_.reset();
        return ControlAnswer::CANCELLED;
    }

    if (!bind_row(bindings, asked.row, asked.device, pressed, held)) {
        return ControlAnswer::REFUSED;
    }

    asked_.reset();
    return ControlAnswer::BOUND;
}

bool ControlQuestion::holds(controls::GamepadAxis axis, bool pushed) {
    if (held_axis_ != axis) {
        return false;
    }

    if (!pushed) {
        held_axis_.reset();
    }

    return pushed;
}

}  // namespace wh::app
