// SPDX-License-Identifier: GPL-3.0-or-later
#include <rml_names.hh>

namespace wh::rmlui {

using Rml::Input::KeyIdentifier;

KeyIdentifier rml_key(ui::Key key) {
    switch (key) {
    case ui::Key::UP:
        return Rml::Input::KI_UP;
    case ui::Key::DOWN:
        return Rml::Input::KI_DOWN;
    case ui::Key::LEFT:
        return Rml::Input::KI_LEFT;
    case ui::Key::RIGHT:
        return Rml::Input::KI_RIGHT;
    case ui::Key::HOME:
        return Rml::Input::KI_HOME;
    case ui::Key::END:
        return Rml::Input::KI_END;
    case ui::Key::PAGE_UP:
        return Rml::Input::KI_PRIOR;
    case ui::Key::PAGE_DOWN:
        return Rml::Input::KI_NEXT;
    case ui::Key::RETURN:
        return Rml::Input::KI_RETURN;
    case ui::Key::TAB:
        return Rml::Input::KI_TAB;
    case ui::Key::SPACE:
        return Rml::Input::KI_SPACE;
    case ui::Key::BACKSPACE:
        return Rml::Input::KI_BACK;
    case ui::Key::DELETE:
        return Rml::Input::KI_DELETE;
    case ui::Key::ESCAPE:
        return Rml::Input::KI_ESCAPE;
    case ui::Key::A:
        return Rml::Input::KI_A;
    case ui::Key::C:
        return Rml::Input::KI_C;
    case ui::Key::V:
        return Rml::Input::KI_V;
    case ui::Key::X:
        return Rml::Input::KI_X;
    case ui::Key::Q:
        return Rml::Input::KI_Q;
    case ui::Key::E:
        return Rml::Input::KI_E;
    case ui::Key::F5:
        return Rml::Input::KI_F5;
    case ui::Key::F6:
        return Rml::Input::KI_F6;
    case ui::Key::F7:
        return Rml::Input::KI_F7;
    }

    return Rml::Input::KI_UNKNOWN;
}

KeyIdentifier rml_key(ui::UIAction action) {
    switch (action) {
    case ui::UIAction::UP:
        return Rml::Input::KI_UP;
    case ui::UIAction::DOWN:
        return Rml::Input::KI_DOWN;
    case ui::UIAction::LEFT:
        return Rml::Input::KI_LEFT;
    case ui::UIAction::RIGHT:
        return Rml::Input::KI_RIGHT;
    case ui::UIAction::ACCEPT:
        return Rml::Input::KI_RETURN;
    // The page's extra actions are F5's, F6's and F7's on the keyboard.
    case ui::UIAction::EXTRA:
        return Rml::Input::KI_F5;
    case ui::UIAction::ALTERNATE:
        return Rml::Input::KI_F6;
    case ui::UIAction::MENU:
        return Rml::Input::KI_F7;
    case ui::UIAction::BACK:
    case ui::UIAction::PREVIOUS_TAB:
    case ui::UIAction::NEXT_TAB:
    case ui::UIAction::PREVIOUS_SECTION:
    case ui::UIAction::NEXT_SECTION:
    case ui::UIAction::PREVIOUS_VALUE:
    case ui::UIAction::NEXT_VALUE:
        return Rml::Input::KI_UNKNOWN;
    }

    return Rml::Input::KI_UNKNOWN;
}

int rml_modifiers(const ui::Modifiers& modifiers) {
    int flags = 0;
    if (modifiers.shift) {
        flags |= Rml::Input::KM_SHIFT;
    }

    if (modifiers.ctrl) {
        flags |= Rml::Input::KM_CTRL;
    }

    if (modifiers.alt) {
        flags |= Rml::Input::KM_ALT;
    }

    return flags;
}

int rml_button(ui::PointerButton button) {
    switch (button) {
    case ui::PointerButton::LEFT:
        return 0;
    case ui::PointerButton::RIGHT:
        return 1;
    case ui::PointerButton::MIDDLE:
        return 2;
    case ui::PointerButton::BACK:
        return 3;
    case ui::PointerButton::FORWARD:
        return 4;
    }

    return 0;
}

sdl::CursorShape cursor_shape(std::string_view name) {
    if (name == "pointer") {
        return sdl::CursorShape::POINTER;
    }

    if (name == "text") {
        return sdl::CursorShape::TEXT;
    }

    // RmlUi's own names for a scroll by dragging with the middle button.
    if (name == "move" || name.starts_with("rmlui-scroll")) {
        return sdl::CursorShape::MOVE;
    }

    if (name == "resize") {
        return sdl::CursorShape::RESIZE;
    }

    if (name == "cross") {
        return sdl::CursorShape::CROSS;
    }

    if (name == "unavailable") {
        return sdl::CursorShape::UNAVAILABLE;
    }

    if (name == "wait") {
        return sdl::CursorShape::WAIT;
    }

    return sdl::CursorShape::ARROW;
}

}  // namespace wh::rmlui
