// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::utils {

// WA's own texts, such as the names in a recording, are Windows-1252 bytes.
// The UTF-8 text of them, up to the first NUL; a control byte, or one the
// code page leaves unassigned, is U+FFFD.
[[nodiscard]] std::string utf8_from_windows_1252(std::span<const std::uint8_t> bytes);

// The Windows-1252 bytes of UTF-8 `text`, as WA keeps a name typed in; none
// when it holds a character the code page doesn't have, a control one, or
// isn't UTF-8.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> windows_1252_from_utf8(std::string_view text);

}  // namespace wh::utils
