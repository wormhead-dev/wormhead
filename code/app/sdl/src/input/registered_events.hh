// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace wh::sdl {

// SDL's event type for FolderDialogAnswered, registered with SDL the first
// time it's asked for: 0 when SDL has no types left, and then no such event
// is pushed or polled.
[[nodiscard]] std::uint32_t folder_dialog_answered_type();

}  // namespace wh::sdl
