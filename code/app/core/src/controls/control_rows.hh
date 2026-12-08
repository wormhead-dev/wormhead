// SPDX-License-Identifier: GPL-3.0-or-later
// The Controls section's rows: what a player names a key or a button for,
// each the actions of wh-controls it binds, one list for the keyboard and
// the mouse's buttons and one for the gamepad. A row with no actions for the
// keyboard shows what does it there instead, which can't be changed. The
// screen's rows keep the Shift, Ctrl and Alt held with a key, as WA's
// Delete and Shift+Delete are two keys.
#pragma once

#include <controls/control_asked.hh>
#include <controls/held_modifiers.hh>

#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/events/control.hh>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace wh::app {

// The rows whose keys come off each other: a key is one row's in its part,
// and may be another part's too.
enum class ControlPart : std::uint8_t {
    // The match's, the screen's and a replay's.
    MATCH,
    // The open weapon panel's, which takes its keys while it is open.
    PANEL,
    // The open chat line's and its history's, which WA's own keys share with
    // the match: Ctrl+Up shows fewer lines, and Up aims.
    CHAT,
};

struct ControlRow {
    std::string_view name;
    std::span<const controls::Action> keys = {};
    std::span<const controls::Action> pad = {};
    // What does it where the keyboard has no actions.
    std::string_view keys_fixed = {};
    // What does it too on the keyboard's side, whatever keys it has: the
    // mouse's wheel, which zooms.
    std::string_view keys_also = {};
    ControlPart part = ControlPart::MATCH;
    // A whole stick's, which is no other row's: the view's.
    bool stick = false;
    // What the screen shows, a part of the match's: its keys are each the
    // key with the Shift, Ctrl and Alt held with it.
    bool screen = false;
    // A replay's, a recording's or the instant replay's, a part of the
    // match's: its keys may be those the match keeps for its weapons.
    bool replay = false;
    // The chat's, shown together: its keys are each the key with the Shift,
    // Ctrl and Alt held with it. Opening the line is the match's part, as a
    // key that opens it does nothing else in the frame; the rest is the
    // chat's, read while the line is open, so no key the line types or
    // edits with may be theirs.
    bool chat = false;
};

[[nodiscard]] std::span<const ControlRow> control_rows();

// Whether `row`'s keys keep the Shift, Ctrl and Alt held with them: the
// screen's and the chat's.
[[nodiscard]] bool keeps_modifiers(const ControlRow& row);

// The column a control is in: the mouse's buttons are the keyboard's.
[[nodiscard]] ControlDevice device_of(controls::Control control);

// Whether `row` may take `control` for `device`: a key, a mouse button, a
// gamepad's button, a stick's direction or a trigger of its device, but
// Escape, which leaves the question as it was, and Guide, which the system
// takes; for a stick's row, a direction of a stick alone.
[[nodiscard]] bool bindable(controls::Control control, const ControlRow& row, ControlDevice device);

// Whether `key` is Shift, Ctrl or Alt, left or right.
[[nodiscard]] bool is_modifier(controls::Control key);

// Row `row`'s `device` actions bound to `control` alone, the other device's
// controls kept, the keys first as WA's are; on a row that keeps modifiers
// a key needs Shift, Ctrl and Alt as `held` has them, but for one of the
// three itself. What a match would take for `control` comes off every other
// row of the same part (ControlPart).
// A stick's row takes the whole stick, its four directions off every other
// row, and a stick's direction takes it off the stick's row. The aim's hold
// follows the aim's rows, as WA's Up and Down hold it. False, and nothing
// changed, for a row past the last, a device the row has no actions for, a
// control the row may not take, for the match's and the chat's rows but a
// replay's, a control one of the match's actions that no row shows holds,
// such as a weapon's F-key or a fuse's digit, or, for the chat's part, a key
// the open line takes: one that types with neither Ctrl nor Alt held, or with
// both (AltGr), or one of its editing keys or F-keys.
bool bind_row(controls::BindingSet& set, std::size_t row, ControlDevice device, controls::Control control,
              HeldModifiers held = {});

// Whether row `row` has `control` for `device` already, as a match reads it
// (Right Shift is Left Shift there), on a row that keeps modifiers with
// `held`; for a
// stick's row, whether `control` is a direction of the row's stick. False
// for a row past the last.
[[nodiscard]] bool row_has(const controls::BindingSet& set, std::size_t row, ControlDevice device,
                           controls::Control control, HeldModifiers held = {});

// `control` as the page names it: "Space", "Left Shift", "Keypad 5", "A",
// "D-pad up", "Left stick left".
[[nodiscard]] std::string control_label(controls::Control control);

// What row `row` shows for `device`: its controls' labels, each after the
// Shift, Ctrl and Alt it needs ("Shift+Delete"), " / " between them, "None"
// for none, or its fixed text.
[[nodiscard]] std::string row_text(const controls::BindingSet& set, std::size_t row, ControlDevice device);

}  // namespace wh::app
