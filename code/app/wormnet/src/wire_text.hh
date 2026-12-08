// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace wh::wormnet {

// The texts on the wire, WormNET's and the local network's, are
// Windows-1252 bytes kept in strings. A text as UTF-8; the servers' 0xA0
// for a space in a name is a plain space.
[[nodiscard]] std::string utf8_from_wire(std::string_view text);

// A text typed in, as the wire's bytes. A character the code page does not
// have is a '?', and so is one cut short, which takes none of what follows
// it.
[[nodiscard]] std::string wire_from_utf8(std::string_view text);

// A text's bytes, as a socket sends them.
[[nodiscard]] std::vector<std::uint8_t> bytes_of(std::string_view text);

}  // namespace wh::wormnet
