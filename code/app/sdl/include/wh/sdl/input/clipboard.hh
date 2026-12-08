// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <string>

namespace wh::sdl {

// UTF-8; empty when the clipboard holds no text.
[[nodiscard]] std::string clipboard_text();
[[nodiscard]] std::expected<void, std::string> set_clipboard_text(const std::string& text);

}  // namespace wh::sdl
