// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace wh::sdl {

// SDL's own messages, at every priority, go to spdlog's default logger, which
// alone decides what is shown.
void forward_logs_to_spdlog();

}  // namespace wh::sdl
