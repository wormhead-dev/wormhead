// SPDX-License-Identifier: GPL-3.0-or-later
// What an app hands wh-controls: one event from a device, in the order they
// happened. The app translates its platform's events into these; nothing here
// knows a platform.
#pragma once

#include <wh/controls/events/gamepad_axis_event.hh>
#include <wh/controls/events/gamepad_button_event.hh>
#include <wh/controls/events/gamepad_event.hh>
#include <wh/controls/events/key_event.hh>
#include <wh/controls/events/lock_event.hh>
#include <wh/controls/events/pointer_button_event.hh>
#include <wh/controls/events/pointer_motion.hh>
#include <wh/controls/events/text_event.hh>
#include <wh/controls/events/wheel_event.hh>

#include <variant>

namespace wh::controls {

using InputEvent = std::variant<KeyEvent, LockEvent, TextEvent, PointerMotion, PointerButtonEvent, WheelEvent,
                                GamepadButtonEvent, GamepadAxisEvent, GamepadEvent>;

}  // namespace wh::controls
