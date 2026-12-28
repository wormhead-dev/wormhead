// SPDX-License-Identifier: GPL-3.0-or-later
// The player's own schemes: the .wsc files in the game's User\Schemes, which
// WA lists in its scheme box after the built-ins, saves and deletes. Any
// WORMHEAD rules for a scheme sit beside it in a matching .wscx file, so the
// .wsc file stays WA 3.8.1 byte-identical.
#pragma once

#include <wh/game/schemes/match_scheme.hh>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

// The folder of the player's schemes, by WA's own path.
inline constexpr std::string_view USER_SCHEMES = "User\\Schemes";

// The most characters a scheme's name takes here. WA checks none, and a
// longer one doesn't fit the page's scheme box.
inline constexpr std::size_t MOST_SCHEME_NAME = 32;

// The scheme files in the game folder `game_folder`, in order ignoring case,
// each read as WA reads it when it is picked, along with any matching ".wscx"
// WORMHEAD rules file beside it. Not WA's exports of its own schemes
// ("{{01}} Beginner.wsc" to "{{13}}"), which its box lists as the built-ins,
// nor a name with '<', '>' or '\', which it leaves out. Orphan ".wscx" files
// are not listed.
[[nodiscard]] std::vector<UserScheme> read_user_schemes(const std::filesystem::path& game_folder);

// Why a name typed can't be a scheme's.
enum class SchemeNameError : std::uint8_t {
    EMPTY,
    TOO_LONG,   // more than MOST_SCHEME_NAME
    CHARACTER,  // a control character, or one of \ / : * ? " < > |, which no Windows name takes
    DEVICE,     // a name Windows keeps for a device, CON, NUL, COM1 and the like
    BUILTIN,    // "{{01}}" to "{{13}}" first, which the game lists as a built-in scheme
    CODE_PAGE,  // a letter the system's narrow encoding can't hold, nor the game's names
};

// The name a scheme saves as from what the player typed in UTF-8, as WA's
// Save takes the scheme box's text: spaces at either end and a last ".wsc"
// dropped. It is in the system's narrow encoding, as read_user_schemes
// lists the files and as WA names them, so a name saved in WA, in letters of
// the code page, saves again as itself. Unlike WA, which writes whatever it
// gets, a name Windows can't hold, or the game would list as another, is
// refused.
[[nodiscard]] std::expected<std::string, SchemeNameError> user_scheme_name(std::string_view typed);

// Whether the player has a scheme file named `name`, in any case.
[[nodiscard]] bool has_user_scheme(const std::filesystem::path& game_folder, std::string_view name);

// Why a scheme isn't saved or deleted, or not all of it.
struct SchemeFileError {
    // Why not, as the player can act on it.
    std::string reason;
    // Whether the scheme's own file is written or taken away all the same,
    // so that only the ".wscx" file of its WORMHEAD rules is as it was.
    bool rules_only = false;
};

// `scheme` saved as the file `name` (user_scheme_name's), as WA's Save writes
// it: "SCHM", the oldest version that keeps it, and that much of its bytes.
// Active WORMHEAD rules are written beside it to `name` with ".wscx"; default
// rules write no ".wscx" and remove any stale one. Each of the two files is
// replaced whole, or left as it was. The scheme goes first: where its rules
// then can't be written, the rules file from before stays and the error says
// that only the rules are left out.
[[nodiscard]] std::expected<void, SchemeFileError> save_user_scheme(const std::filesystem::path& game_folder,
                                                                    std::string_view name, const MatchScheme& scheme);

// The player's file `name` taken away, as WA's Delete does, and then any
// matching ".wscx" file beside it. Where only that second file stays, the
// error says so.
[[nodiscard]] std::expected<void, SchemeFileError> delete_user_scheme(const std::filesystem::path& game_folder,
                                                                      std::string_view name);

}  // namespace wh::game
