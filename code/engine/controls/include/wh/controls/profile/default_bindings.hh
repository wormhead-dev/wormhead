// SPDX-License-Identifier: GPL-3.0-or-later
// The bindings a new player starts with: WA.exe's keys (wa_bindings.hh), and a
// game controller's buttons and sticks after them, by position (SOUTH is the
// bottom face button whatever its label: Xbox's A, PlayStation's cross).
//
// The pointer's buttons are the mouse's own, as in WA.exe, then the
// gamepad's: the right shoulder is the left button, which picks from the
// panel, places a target and drags the camera, and NORTH the right one,
// which opens and closes the weapon panel.
//
// The gamepad: the left stick walks and aims (and turns a direction or a
// girder's shape, and holds the aim as Up and Down do), and the D-pad's left
// and right walk too; SOUTH fires (and skips a replay's slow motion), EAST
// jumps, WEST jumps backwards. The left shoulder moves to the next worm, the
// D-pad's up steps the fuse or the count and its down turns the bounce
// over; the left stick's click keeps the worm facing its way, the right
// stick's centres the camera; BACK asks for the instant replay, START opens
// and closes the pause menu, EAST backs out of it.
//
// A front end's own weapon panel (MatchInput::set_own_panel) has buttons of
// its own: the D-pad and the left stick move its lit cell, SOUTH picks and
// EAST closes it; the keyboard is WA.exe's there. A front end's own view
// zooms in with the right trigger and out with the left one, and the right
// stick moves the pointer (devices/stick_pointer.hh), which moves the camera
// and the cursor.
#pragma once

#include <wh/controls/actions/binding_set.hh>

namespace wh::controls {

[[nodiscard]] BindingSet default_bindings();

}  // namespace wh::controls
