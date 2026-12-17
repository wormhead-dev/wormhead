// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::http -- the HTTP half of WormNET as the browse list and
// a hosted game use it: the request text WA.exe 3.8.1 sends, the paths of the
// pages they ask for (the list's Login.asp and GameList.asp, a hosted game's
// Game.asp), and the parts of an answer they read (the status, the cookies,
// the server's messages, the ids it gives and the body).
//
// The request is byte for byte WA.exe's: an absolute "Http://host:port/path"
// target, HTTP/1.0, WA's User-Agent and Pragma lines, the stored cookies, no
// Host line. The answer is read whole, after the server closed the connection,
// as HTTP/1.0 answers end.
//
// Texts are bytes (std::string), in the servers' code page (Windows-1252);
// nothing here converts them.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::protocol::wormnet::http {

// The pages' folder on every WormNET server.
inline constexpr std::string_view SCRIPT_ROOT = "/wormageddonweb/";

inline constexpr std::uint16_t DEFAULT_PORT = 80;

// The game port a Create names by the address alone (WA.exe compares it with
// 17011).
inline constexpr std::int32_t DEFAULT_GAME_PORT = 17011;

// The "?" flag value passed to flag_index() when the player has chosen no
// country flag (maps to Loc=49 on the list).
inline constexpr std::int32_t UNKNOWN_FLAG = 50;

// The ids the server gives (SetGameId, SetUserId) are kept in 40-byte buffers:
// an id of 40 bytes or more is kept as none.
inline constexpr std::size_t ID_CAPACITY = 40;

// The answer is read until the server closes; a front end stops reading past
// this many bytes and reports the request failed. WA.exe parses through a
// 10000-byte window; the browse list's pages are far below this bound.
inline constexpr std::size_t MAX_RESPONSE_SIZE = std::size_t{1024} * 1024;

// The edition WA.exe names in its User-Agent and IRC realname.
enum class Edition : std::uint8_t {
    CD,
    STEAM,
    NONE,
};

// " (CD)", " (Steam)" or "".
std::string_view edition_suffix(Edition edition);

// One stored cookie: the text before the first '=' and the text after it, up
// to the first ';'.
struct Cookie {
    std::string name;
    std::string value;

    friend bool operator==(const Cookie&, const Cookie&) = default;
};

// Session headers a WormNET server sets in response headers (PlayerLevel and
// SetUserId) and expects echoed back on subsequent requests.
struct SessionHeaders {
    std::string user_level;
    std::string user_server_ident;

    friend bool operator==(const SessionHeaders&, const SessionHeaders&) = default;
};

// The request bytes for `path` (relative to script_root, query included):
//   GET Http://<host>:<port>/wormageddonweb/<path> HTTP/1.0\r\n
//   User-Agent: T17Client/3.8.1<edition suffix>\r\n
//   Pragma: No-Cache\r\n
//   [Cookie: a=b; c=d\r\n]
//   [UserLevel: <level>\r\n]
//   [UserServerIdent: <user id>\r\n]
//   \r\n
std::string request_text(std::string_view host, std::uint16_t port, std::string_view path, Edition edition,
                         std::span<const Cookie> cookies, const SessionHeaders& headers = {});

// Login.asp with the empty name, password and address the server-list pages
// link to (WA/graphics/ServerLobby/ServerList.htm). The answer names the IRC
// server in a <CONNECT> tag (page.hh).
std::string login_path();

// RequestChannelScheme.asp for a channel; one leading '#' is left out.
std::string request_channel_scheme_path(std::string_view channel);

// GameList.asp for a channel; one leading '#' is left out (as WA.exe asks for
// it). The name is appended raw, as WA.exe does; channel names hold no byte a
// request line cannot carry.
std::string game_list_path(std::string_view channel);

// Game.asp's Create, from the game record a hosted game fills:
//   Game.asp?Cmd=Create&Name=<encode_game_name(name)>&HostIP=<address>[:<port>]
//   &Nick=<nick>[&Pwd=1]&Chan=<channel, one '#' left out>&Loc=<loc>&Type=<type>
// The port is left out when it is DEFAULT_GAME_PORT; every value but the
// name goes raw.
struct CreateGame {
    // The game's name as typed (Windows-1252).
    std::string name;
    // The address the players connect to (the options' address, the IRC
    // server's word for the host, or the local address of the HTTP
    // connection).
    std::string address;
    std::int32_t port = DEFAULT_GAME_PORT;
    std::string nick;
    // Pwd=1 when the game has a password; the password is never sent.
    bool password = false;
    // The channel the game is listed in, with or without its '#'.
    std::string channel;
    // The host's flag on WormNET's list (flag_index).
    std::int32_t loc = -1;
    // The host's country: its two letters in order, read as a little-endian
    // word ("PL" is 0x4C50); 0 when none is set.
    std::uint16_t country = 0;

    friend bool operator==(const CreateGame&, const CreateGame&) = default;
};

// Game.asp's Close, sent as the host starts the match or leaves the lobby.
// An unranked game has no host or guest id and the game type "0".
struct CloseGame {
    std::string game_id;
    // The game's name as typed (sent through encode_game_name).
    std::string name;
    std::string host_id;
    std::string guest_id;
    std::string game_type{"0"};

    friend bool operator==(const CloseGame&, const CloseGame&) = default;
};

// The game's name as Game.asp takes it, up to its first NUL: ASCII spaces
// (0x20) go as raw 0xA0 (non-breaking space, as WA.exe's host-game dialog
// turns them into so Game.asp does not strip them), bytes 0x01 to 0x1F, '#',
// '+' and a '%' before two hex digits as "%XX" of themselves, and '"', '&',
// the apostrophe, '<', '>' and '\' as "%10" to "%15"; every other byte raw.
std::string encode_game_name(std::string_view name);

// The Create path, the Close path, and Game.asp's Failed (when a client
// reports a failed join):
//   Game.asp?Cmd=Failed&GameID=<game id>&UserID=<user id>
std::string create_game_path(const CreateGame& game);
std::string close_game_path(const CloseGame& game);
std::string failed_game_path(std::string_view game_id, std::string_view user_id);

// Create's Type: 0x64870000 plus the country word.
std::int32_t game_type_value(std::uint16_t country);

// A two-letter ISO 3166-1 country code (ASCII letters, case-insensitive) as
// the little-endian word CreateGame::country carries ("PL" is 0x4C50); 0 when
// the text is not two ASCII letters.
[[nodiscard]] std::uint16_t country_word(std::string_view code);

// Create's Loc for a two-letter ISO country code: its classic WormNET flag
// index (0 to 48) when WA.exe lists one for it, or 49 (the "?" slot, from
// which WA.exe 3.8.1 reads extended flags out of Type) for any other or empty
// code.
[[nodiscard]] std::int32_t country_flag_index(std::string_view code);

// Create's Loc for one of WA.exe's flags: a flag of 51 or more, or none (0),
// is -1; 1 to 49 are one less; any other is 49.
std::int32_t flag_index(std::int32_t flag);

// Whether WA.exe lists a hosted game at this address: it refuses none,
// "0.0.0.0" and "127.0.0.1" (whole, case-sensitive matches) and says why.
bool listable_address(std::string_view address);

// An id as WA.exe keeps it: the text up to its first NUL, none when that is
// ID_CAPACITY bytes or more.
std::string kept_id(std::string_view id);

// A session header value kept for subsequent HTTP requests: the text up to its
// first NUL, with control bytes below 0x20 removed, or empty when ID_CAPACITY
// bytes or more.
std::string kept_header_value(std::string_view value);

struct Response {
    // The status code of the first line, 1000 when it is not "HTTP/" and a
    // number (WA.exe starts from 1000).
    std::int32_t status = 1000;
    // Set-Cookie values, in order.
    std::vector<Cookie> cookies;
    // The text of a FatalError, RetryError or Error header: the server
    // refuses the client. WA.exe reads values two bytes past "Name: " (the
    // servers send "Name: : value"); both forms are taken here, as for
    // every value below.
    std::optional<std::string> error;
    // A ServerInformation header's text, which WA.exe keeps with Error's: a
    // hosted game's Create that gets either is refused.
    std::optional<std::string> information;
    // SetGameId's, SetUserId's and PlayerLevel's values (the last of each).
    std::optional<std::string> game_id;
    std::optional<std::string> user_id;
    std::optional<std::string> player_level;
    // Everything after the blank line that ends the headers.
    std::string body;

    [[nodiscard]] bool ok() const { return status >= 200 && status < 300; }
};

// Reads a whole answer. Header lines end with CR LF or LF alone; an answer
// without a blank line is all headers and no body.
Response parse_response(std::span<const std::uint8_t> bytes);

// Stores a cookie as WA.exe's store would send it next: a cookie of a name
// already stored replaces it, in its place (WA.exe keeps both and sends
// both; one per name is what a browser does and what the servers expect).
void store_cookie(std::vector<Cookie>& jar, const Cookie& cookie);

}  // namespace wh::protocol::wormnet::http
