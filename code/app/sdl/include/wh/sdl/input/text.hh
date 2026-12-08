// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <string_view>

namespace wh::sdl {

// The code points of UTF-8 text, up to its end or a NUL. A broken sequence is
// U+FFFD, as SDL decodes it.
[[nodiscard]] std::u32string code_points(std::string_view text);

}  // namespace wh::sdl
