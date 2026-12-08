// SPDX-License-Identifier: GPL-3.0-or-later
#include <rml_input.hh>

#include <rml_names.hh>

#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/Types.h>

namespace wh::rmlui {

namespace {

int pixel(float position) { return static_cast<int>(position); }

}  // namespace

// RmlUi's Process calls return true when the event went on past the page
// unused, so the page took what they return false for.

bool process(Rml::Context& context, const ui::KeyChanged& changed) {
    // A page's extra actions are once a press, as a gamepad's buttons are.
    // The repeats go on: in a match they are the game's, and a menu's page
    // holds every key anyway.
    const bool extra = changed.key == ui::Key::F5 || changed.key == ui::Key::F6 || changed.key == ui::Key::F7;
    if (extra && changed.repeat) {
        return false;
    }

    const Rml::Input::KeyIdentifier key = rml_key(changed.key);
    const int modifiers = rml_modifiers(changed.modifiers);
    if (!changed.down) {
        return !context.ProcessKeyUp(key, modifiers);
    }

    bool passed = context.ProcessKeyDown(key, modifiers);
    // The platform types no text for Enter; a text area takes it as a new line.
    if (changed.key == ui::Key::RETURN) {
        passed = context.ProcessTextInput('\n') && passed;
    }

    return !passed;
}

bool process(Rml::Context& context, const ui::ActionChanged& changed) {
    const Rml::Input::KeyIdentifier key = rml_key(changed.action);
    // Going back, the tabs and the sections are the screen's: RmlUi has no key
    // for them.
    if (key == Rml::Input::KI_UNKNOWN) {
        return false;
    }

    if (!changed.down) {
        return !context.ProcessKeyUp(key, 0);
    }

    return !context.ProcessKeyDown(key, 0);
}

bool process(Rml::Context& context, const ui::TextTyped& typed) { return !context.ProcessTextInput(typed.text); }

bool process(Rml::Context& context, const ui::PointerMoved& moved) {
    return !context.ProcessMouseMove(pixel(moved.x), pixel(moved.y), rml_modifiers(moved.modifiers));
}

bool process(Rml::Context& context, const ui::PointerButtonChanged& changed) {
    const int modifiers = rml_modifiers(changed.modifiers);
    // A press lands where it is, even with no move before it.
    context.ProcessMouseMove(pixel(changed.x), pixel(changed.y), modifiers);
    // SDL itself keeps the mouse captured while a button is down, so a drag
    // that leaves the window still gets its release.
    if (changed.down) {
        return !context.ProcessMouseButtonDown(rml_button(changed.button), modifiers);
    }

    return !context.ProcessMouseButtonUp(rml_button(changed.button), modifiers);
}

bool process(Rml::Context& context, const ui::PointerWheel& turned) {
    // RmlUi scrolls down for a positive turn, and the wheel's is away from
    // the user.
    const Rml::Vector2f delta(turned.x, -turned.y);
    return !context.ProcessMouseWheel(delta, rml_modifiers(turned.modifiers));
}

// The pointer leaving is no page's to take.
bool process(Rml::Context& context, const ui::PointerLeft& /*left*/) {
    context.ProcessMouseLeave();
    return false;
}

}  // namespace wh::rmlui
