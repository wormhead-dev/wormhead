// SPDX-License-Identifier: GPL-3.0-or-later
// The tags of a WormNET page the browse list reads: the scanner, CONNECT and
// GAME rows.
#include <wh/protocol/wormnet/page.hh>

#include <wormnet/text.hh>

#include <wh/ids/ascii.hh>

#include <algorithm>
#include <array>
#include <limits>

namespace wh::protocol::wormnet::page {

namespace {

using ids::starts_with_ignoring_case;
using text::is_digit;

constexpr std::string_view CONNECT_TAG = "CONNECT";
constexpr std::string_view GAME_TAG = "GAME";
constexpr std::string_view PASSWORD_KEY = "IRCPASS=";

constexpr std::uint32_t DECIMAL_BASE = 10;
// WA.exe's number reader refuses a digit above 7 (8 when negative) once the
// value reaches 214748364.
constexpr std::int32_t OVERFLOW_GUARD = 0x0CCCCCCC;
constexpr std::uint32_t LARGEST_LAST_DIGIT = 7;
constexpr std::uint32_t COUNTRY_TAG_MASK = 0xFFFF0000;
constexpr std::uint32_t BYTE_MASK = 0xFF;
constexpr unsigned BYTE_BITS = 8;

// The bytes the game's name encoding sends for " & ' < > \.
constexpr char FIRST_ESCAPED = 0x10;
constexpr std::array<char, 6> ESCAPED_CHARACTERS{'"', '&', '\'', '<', '>', '\\'};

// A tag's text after its name and the one space WA.exe skips.
std::string_view argument_of(std::string_view tag, std::string_view name) {
    tag.remove_prefix(name.size());

    if (tag.starts_with(' ')) {
        tag.remove_prefix(1);
    }

    return tag;
}

std::optional<std::uint16_t> port_number(std::string_view digits) {
    if (digits.empty() || !std::ranges::all_of(digits, is_digit)) {
        return std::nullopt;
    }

    std::uint32_t port = 0;

    for (const char digit : digits) {
        port = port * DECIMAL_BASE + static_cast<std::uint32_t>(digit - '0');

        if (port > std::numeric_limits<std::uint16_t>::max()) {
            return std::nullopt;
        }
    }

    if (port == 0) {
        return std::nullopt;
    }

    return static_cast<std::uint16_t>(port);
}

std::optional<IrcServer> irc_server_of(std::string_view argument) {
    IrcServer server;
    const std::size_t password = argument.find(PASSWORD_KEY);
    if (password != std::string_view::npos) {
        server.password = std::string(argument.substr(password + PASSWORD_KEY.size()));
        argument = argument.substr(0, password);
    }

    while (argument.ends_with(' ')) {
        argument.remove_suffix(1);
    }

    const std::size_t colon = argument.find(':');
    if (colon != std::string_view::npos) {
        const auto port = port_number(argument.substr(colon + 1));
        if (!port) {
            return std::nullopt;
        }

        server.port = *port;
        argument = argument.substr(0, colon);
    }

    if (argument.empty()) {
        return std::nullopt;
    }

    server.host = std::string(argument);
    return server;
}

// atol: spaces and tabs first, a sign, the digits; clamped to a 32-bit long.
std::int32_t atol_value(std::string_view text) {
    const std::size_t start = text.find_first_not_of(" \t\n\v\f\r");
    text = start == std::string_view::npos ? std::string_view{} : text.substr(start);

    const bool negative = text.starts_with('-');
    if (negative || text.starts_with('+')) {
        text.remove_prefix(1);
    }

    constexpr std::int64_t LARGEST = std::numeric_limits<std::int32_t>::max();
    std::int64_t value = 0;

    for (std::size_t index = 0; index < text.size() && is_digit(text[index]); ++index) {
        value = std::min(value * DECIMAL_BASE + (text[index] - '0'), LARGEST + 1);
    }

    return static_cast<std::int32_t>(negative ? -value : std::min(value, LARGEST));
}

std::string decode_name(std::string_view name) {
    std::string decoded(name);
    for (char& letter : decoded) {
        const auto index = static_cast<std::size_t>(static_cast<unsigned char>(letter - FIRST_ESCAPED));
        if (index < ESCAPED_CHARACTERS.size()) {
            letter = ESCAPED_CHARACTERS.at(index);
        }
    }

    return decoded;
}

}  // namespace

std::vector<std::string> tags(std::string_view body) {
    std::vector<std::string> found;
    std::string tag;
    bool inside = false;

    for (const char letter : body.substr(0, body.find('\0'))) {
        if (letter == '\r' || letter == '\n') {
            continue;
        }

        if (letter == '<') {
            tag.clear();
            inside = true;
            continue;
        }

        if (letter == '>') {
            if (inside) {
                found.push_back(tag);
            }

            inside = false;
            continue;
        }

        if (inside && tag.size() < MAX_TAG_SIZE) {
            tag.push_back(letter);
        }
    }

    return found;
}

std::optional<IrcServer> find_irc_server(std::string_view body) {
    for (const std::string& tag : tags(body)) {
        if (starts_with_ignoring_case(tag, CONNECT_TAG)) {
            return irc_server_of(argument_of(tag, CONNECT_TAG));
        }
    }

    return std::nullopt;
}

std::optional<std::int32_t> parse_decimal(std::string_view token) {
    const bool negative = token.starts_with('-');
    if (negative) {
        token.remove_prefix(1);
    }

    std::uint32_t value = 0;

    for (const char letter : token) {
        if (!is_digit(letter)) {
            return std::nullopt;
        }

        const auto digit = static_cast<std::uint32_t>(letter - '0');
        const auto signed_value = static_cast<std::int32_t>(value);
        if (signed_value >= OVERFLOW_GUARD && digit > LARGEST_LAST_DIGIT + (negative ? 1U : 0U)) {
            return std::nullopt;
        }

        if (signed_value < 0) {
            return std::nullopt;
        }

        value = value * DECIMAL_BASE + digit;
    }

    return static_cast<std::int32_t>(negative ? 0U - value : value);
}

std::optional<std::string> GameRow::country() const {
    const auto tagged = static_cast<std::uint32_t>(type);
    if ((tagged & COUNTRY_TAG_MASK) != COUNTRY_TYPE_TAG) {
        return std::nullopt;
    }

    const std::array<char, 2> letters{static_cast<char>(tagged & BYTE_MASK),
                                      static_cast<char>((tagged >> BYTE_BITS) & BYTE_MASK)};
    if (letters[0] == 0 || letters[1] == 0) {
        return std::nullopt;
    }

    return std::string(letters.begin(), letters.end());
}

std::string GameRow::address_host() const { return address.substr(0, address.find(':')); }

std::uint16_t GameRow::address_port() const {
    const std::size_t colon = address.find(':');
    if (colon == std::string::npos) {
        return DEFAULT_GAME_PORT;
    }

    const auto port = static_cast<std::uint16_t>(static_cast<std::uint32_t>(atol_value(address.substr(colon + 1))));
    return port == 0 ? DEFAULT_GAME_PORT : port;
}

std::optional<GameRow> parse_game_row(std::string_view fields) {
    GameRow row;
    std::size_t field = 0;
    std::size_t position = 0;
    bool numbers_ok = true;

    while (numbers_ok && position < fields.size()) {
        if (fields[position] == ' ') {
            ++position;
            continue;
        }

        const std::size_t space = fields.find(' ', position);
        const std::string_view token =
            fields.substr(position, space == std::string_view::npos ? fields.size() - position : space - position);
        position += token.size();

        std::int32_t* number = nullptr;

        switch (field) {
        case 0:
            row.name = decode_name(token.substr(0, MAX_NAME_SIZE));
            break;
        case 1:
            row.host = std::string(token.substr(0, MAX_NAME_SIZE));
            break;
        case 2:
            row.address = token.size() <= MAX_ADDRESS_SIZE ? std::string(token) : std::string();
            break;
        case 3:
            number = &row.flag;
            break;
        case 4:
            number = &row.joinable;
            break;
        case 5:
            number = &row.password;
            break;
        case 6:
            number = &row.id;
            break;
        default:
            // The type; WA.exe reads nothing after it.
            row.type = parse_decimal(token).value_or(0);
            position = fields.size();
            break;
        }

        if (number != nullptr) {
            const auto value = parse_decimal(token);
            numbers_ok = value.has_value();
            *number = value.value_or(0);
        }

        ++field;
    }

    if (!numbers_ok || row.id == 0) {
        return std::nullopt;
    }

    return row;
}

std::vector<GameRow> game_rows(std::string_view body) {
    std::vector<GameRow> rows;

    for (const std::string& tag : tags(body)) {
        if (!starts_with_ignoring_case(tag, GAME_TAG)) {
            continue;
        }

        const auto row = parse_game_row(argument_of(tag, GAME_TAG));
        if (row && std::ranges::find(rows, row->id, &GameRow::id) == rows.end()) {
            rows.push_back(*row);
        }
    }

    return rows;
}

}  // namespace wh::protocol::wormnet::page
