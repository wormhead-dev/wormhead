// SPDX-License-Identifier: GPL-3.0-or-later
// The names the player types for the files it saves in the game's folder,
// schemes and maps, and the names WA's lists leave out.
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace wh::game {

// Why a name typed can't be a file's.
enum class FileNameError : std::uint8_t {
    EMPTY,
    TOO_LONG,   // more characters than the file's kind takes
    CHARACTER,  // a control character, or one of \ / : * ? " < > |, which no Windows name takes
    DEVICE,     // a name Windows keeps for a device, CON, NUL, COM1 and the like
    CODE_PAGE,  // a letter the system's narrow encoding can't hold, nor the game's names
};

// The name a file saves as from what the player typed in UTF-8, as WA's
// Save buttons take a box's text: spaces at either end and a last one of
// `extensions` (".wsc"), in any case, dropped; at most `most` characters.
// It is in the system's narrow encoding, as GameFolder::entries lists the
// files and as WA names them, so a name saved in WA, in letters of the
// code page, saves again as itself. Unlike WA, which writes whatever it
// gets, a name Windows can't hold is refused.
[[nodiscard]] std::expected<std::string, FileNameError> typed_file_name(std::string_view typed,
                                                                        std::span<const std::string_view> extensions,
                                                                        std::size_t most);

// Whether WA's lists show a file or folder named `name`: they leave out
// one with '<', '>' or '\'.
[[nodiscard]] bool listed_name(std::string_view name);

}  // namespace wh::game
