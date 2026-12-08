// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wormnet::page -- the tags of a WormNET page body that the browse
// list reads: <CONNECT> in the login answer and the <GAME> rows of a game
// list.
//
// A body is scanned as WA.exe scans it: CR and LF are deleted everywhere, '<'
// starts a tag (a tag already open is dropped), '>' ends one, a tag keeps its
// first 999 bytes, a NUL ends the body. Tag names are compared as WA.exe
// compares them: ASCII letters in any case, by prefix, one space after the
// name skipped. Each body is scanned on its own; WA.exe carries an unclosed
// tag over to the next page.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::protocol::wormnet::page {

// The bytes the game keeps of one tag.
inline constexpr std::size_t MAX_TAG_SIZE = 999;

// The text inside each <...> of a body, in order.
std::vector<std::string> tags(std::string_view body);

inline constexpr std::uint16_t DEFAULT_IRC_PORT = 6667;

// The IRC password a <CONNECT> without IRCPASS= means (as WA.exe connects).
inline constexpr std::string_view DEFAULT_IRC_PASSWORD = "ELSILRACLIHP";

struct IrcServer {
    std::string host;
    std::uint16_t port = DEFAULT_IRC_PORT;
    std::string password{DEFAULT_IRC_PASSWORD};

    friend bool operator==(const IrcServer&, const IrcServer&) = default;
};

// The first <CONNECT host[:port][IRCPASS=password]> of a body (as WA.exe reads
// it): the text after the first "IRCPASS=" is the password, the text before it
// the host, the text after the host's first ':' the port. Spaces at the host's
// end are cut (MyWormNET writes "host IRCPASS=..."; WA.exe keeps the space).
// Nothing when there is no CONNECT, the host is empty or the port is not a
// number from 1 to 65535 (WA.exe connects to whatever atol gives).
std::optional<IrcServer> find_irc_server(std::string_view body);

// A number of a GAME row, as WA.exe reads it: an optional '-' and the digits
// '0' to '9', nothing else; an empty token is 0. Its overflow check is
// WA.exe's, which misses some overflows: those wrap as 32-bit values
// ("3000000000" is -1294967296), and the others fail ("2147483648",
// "99999999999").
std::optional<std::int32_t> parse_decimal(std::string_view token);

// The port of a game address without one (as WA.exe joins it).
inline constexpr std::uint16_t DEFAULT_GAME_PORT = 17011;

// The bytes kept of a game's name and host nick, and the address size a row
// can carry.
inline constexpr std::size_t MAX_NAME_SIZE = 100;
inline constexpr std::size_t MAX_ADDRESS_SIZE = 49;

// The country tag of a game's type: 0x64870000 + the two letters as a
// little-endian u16 (as WA.exe's Create sends it).
inline constexpr std::uint32_t COUNTRY_TYPE_TAG = 0x64870000;

// A flag index that means "the country in the type".
inline constexpr std::int32_t COUNTRY_FLAG = 49;

// <GAME name host address flag joinable password id type>
struct GameRow {
    // The name as the list shows it: the bytes 0x10 to 0x15 the host's client
    // sent for " & ' < > \ are those characters again; the servers send spaces
    // as 0xA0.
    std::string name;
    std::string host;
    // "ip" or "host:port".
    std::string address;
    std::int32_t flag = 0;
    std::int32_t joinable = 1;
    std::int32_t password = 0;
    std::int32_t id = 0;
    std::int32_t type = 0;

    friend bool operator==(const GameRow&, const GameRow&) = default;

    // The two country letters of the type, when it carries the country tag
    // and the letters are not zero.
    [[nodiscard]] std::optional<std::string> country() const;
    // The address without its port, and its port (17011 when it names none
    // or names 0; the text after ':' read as atol and then a u16 would).
    [[nodiscard]] std::string address_host() const;
    [[nodiscard]] std::uint16_t address_port() const;
};

// One GAME tag's text after "GAME". The fields are split at 0x20 only, runs of
// spaces count as one; a name or host keeps its first 100 bytes; an address of
// 50 bytes or more is left empty (WA.exe puts an error text there). A row
// whose flag, joinable, password or id is not a number, or whose id is 0, is
// nothing; a type that is not a number is 0. Fields after the type are
// ignored.
std::optional<GameRow> parse_game_row(std::string_view fields);

// Every GAME row of a game list page, a game id listed twice once (its first
// row, as WA.exe's list keeps it). <GAMELISTSTART> and <GAMELISTEND> only mark
// the list: WA.exe drops the rows not listed again since the last start, and a
// fresh page holds exactly those. A row whose name starts with "start" or
// "end", which WA.exe takes for those marks, is kept.
std::vector<GameRow> game_rows(std::string_view body);

}  // namespace wh::protocol::wormnet::page
