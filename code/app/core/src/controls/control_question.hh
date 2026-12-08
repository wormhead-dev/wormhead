// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <controls/control_asked.hh>
#include <controls/held_modifiers.hh>

#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/events/control.hh>
#include <wh/controls/events/gamepad_axis.hh>

#include <cstdint>
#include <optional>

namespace wh::app {

// What a press did to the Controls row's column asking for one.
enum class ControlAnswer : std::uint8_t {
    NONE,       // nothing asked, no control pressed, or a modifier held for a screen row's key: as it was
    REFUSED,    // a control the row may not take: still asking
    CANCELLED,  // Escape, the left button, a click for the gamepad, or what the row has: as it was
    BOUND,      // the row took it
};

// A Controls row's column asking for the next key or button pressed, and the
// stick or trigger that answered, kept from the pages until it is let go:
// they would take it as a push of their own. A screen row's keys wait past
// Shift, Ctrl and Alt for the key they are held with, and take one of them
// alone when it is let go first.
class ControlQuestion {
public:
    void ask(ControlAsked asked) {
        asked_ = asked;
        held_ = {};
        keyed_ = false;
    }

    void cancel() { asked_.reset(); }

    [[nodiscard]] const std::optional<ControlAsked>& asked() const { return asked_; }

    // The answer `pressed` is; BOUND binds it in `bindings`, which nothing
    // else changes.
    ControlAnswer answer(std::optional<controls::Control> pressed, controls::BindingSet& bindings);

    // The answer letting go of `released` is: on a screen row's keys, a
    // modifier let go before any key was pressed with it is that modifier
    // alone.
    ControlAnswer let_go(std::optional<controls::Control> released, controls::BindingSet& bindings);

    // Whether a move of `axis`, `pushed` past half way or not, is the
    // answer's still: the axis that answered, until it is back short of half
    // way.
    [[nodiscard]] bool holds(controls::GamepadAxis axis, bool pushed);

private:
    // Whether `asked` is a screen row's keys, which wait past `pressed`, a
    // modifier.
    [[nodiscard]] static bool waits_past(ControlAsked asked, controls::Control pressed);

    // `pressed` with `held` held, the answer to `asked`.
    ControlAnswer bind(ControlAsked asked, controls::Control pressed, HeldModifiers held,
                       controls::BindingSet& bindings);

    std::optional<ControlAsked> asked_;
    std::optional<controls::GamepadAxis> held_axis_;
    // The modifiers held since a screen row's keys were asked for.
    HeldModifiers held_;
    // Whether a key was pressed with the modifiers held since: none of them
    // is alone once let go, until all are.
    bool keyed_ = false;
};

}  // namespace wh::app
