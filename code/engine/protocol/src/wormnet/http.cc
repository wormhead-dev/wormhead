// SPDX-License-Identifier: GPL-3.0-or-later
// The WormNET request text, Game.asp's paths and the parts of an answer the
// browse list and a hosted game read.
#include <wh/protocol/wormnet/http.hh>

#include <wormnet/text.hh>

#include <algorithm>
#include <array>
#include <format>
#include <optional>

namespace wh::protocol::wormnet::http {

namespace {

constexpr std::string_view USER_AGENT = "T17Client/3.8.1";
constexpr std::string_view STATUS_PREFIX = "HTTP/";
constexpr std::string_view COOKIE_HEADER = "Set-Cookie:";
constexpr std::array<std::string_view, 3> ERROR_HEADERS{"FatalError:", "RetryError:", "Error:"};
constexpr std::string_view INFORMATION_HEADER = "ServerInformation:";
constexpr std::string_view GAME_ID_HEADER = "SetGameId:";
constexpr std::string_view USER_ID_HEADER = "SetUserId:";
constexpr std::string_view PLAYER_LEVEL_HEADER = "PlayerLevel:";
constexpr std::int32_t GAME_TYPE_BASE = 0x6487'0000;
// The last country flag a WormNET game's listing carries as itself, and the
// first WA.exe lists as none.
constexpr std::int32_t LAST_LISTED_FLAG = 49;
constexpr std::int32_t FIRST_UNLISTED_FLAG = 51;
constexpr std::array<std::string_view, 3> UNLISTABLE_ADDRESSES{"", "0.0.0.0", "127.0.0.1"};
constexpr std::string_view HEX_DIGITS = "0123456789ABCDEF";
constexpr unsigned NIBBLE_BITS = 4;
constexpr unsigned NIBBLE_MASK = 0xF;
constexpr std::int32_t NO_STATUS = 1000;
constexpr int DECIMAL_BASE = 10;
constexpr std::size_t STATUS_DIGITS = 3;
constexpr std::uint8_t FIRST_PRINTABLE = 0x20;
constexpr std::uint8_t NO_BREAK_SPACE = 0xA0;
constexpr unsigned BYTE_BITS = 8;
constexpr std::size_t ISO2_LENGTH = 2;
// By Edition.
constexpr std::array<std::string_view, 3> EDITION_SUFFIXES{" (CD)", " (Steam)", ""};

struct CountryFlag {
    std::uint16_t word;
    std::int32_t index;
};

constexpr std::uint16_t packed_country(char first, char second) {
    return static_cast<std::uint16_t>(static_cast<std::uint8_t>(first) |
                                      (static_cast<std::uint16_t>(static_cast<std::uint8_t>(second)) << BYTE_BITS));
}

constexpr bool is_ascii_letter(char letter) {
    return (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z');
}

// The 49 classic WormNET country flags (Loc 0 to 48), with both "GB" and "UK"
// mapping to the United Kingdom flag (0). Countries outside this table use
// Loc 49 and carry their two-letter code in Type for WA.exe 3.8.1.
constexpr std::array<CountryFlag, 50> CLASSIC_COUNTRY_FLAGS{{
    {packed_country('G', 'B'), 0},  {packed_country('U', 'K'), 0},  {packed_country('A', 'R'), 1},
    {packed_country('A', 'U'), 2},  {packed_country('A', 'T'), 3},  {packed_country('B', 'E'), 4},
    {packed_country('B', 'R'), 5},  {packed_country('C', 'A'), 6},  {packed_country('H', 'R'), 7},
    {packed_country('B', 'A'), 8},  {packed_country('C', 'Y'), 9},  {packed_country('C', 'Z'), 10},
    {packed_country('D', 'K'), 11}, {packed_country('F', 'I'), 12}, {packed_country('F', 'R'), 13},
    {packed_country('G', 'E'), 14}, {packed_country('D', 'E'), 15}, {packed_country('G', 'R'), 16},
    {packed_country('H', 'K'), 17}, {packed_country('H', 'U'), 18}, {packed_country('I', 'S'), 19},
    {packed_country('I', 'N'), 20}, {packed_country('I', 'D'), 21}, {packed_country('I', 'R'), 22},
    {packed_country('I', 'Q'), 23}, {packed_country('I', 'E'), 24}, {packed_country('I', 'L'), 25},
    {packed_country('I', 'T'), 26}, {packed_country('J', 'P'), 27}, {packed_country('L', 'I'), 28},
    {packed_country('L', 'U'), 29}, {packed_country('M', 'Y'), 30}, {packed_country('M', 'T'), 31},
    {packed_country('M', 'X'), 32}, {packed_country('M', 'A'), 33}, {packed_country('N', 'L'), 34},
    {packed_country('N', 'Z'), 35}, {packed_country('N', 'O'), 36}, {packed_country('P', 'L'), 37},
    {packed_country('P', 'T'), 38}, {packed_country('P', 'R'), 39}, {packed_country('R', 'O'), 40},
    {packed_country('R', 'U'), 41}, {packed_country('S', 'G'), 42}, {packed_country('Z', 'A'), 43},
    {packed_country('E', 'S'), 44}, {packed_country('S', 'E'), 45}, {packed_country('C', 'H'), 46},
    {packed_country('T', 'R'), 47}, {packed_country('U', 'S'), 48},
}};

using text::is_digit;
using text::skip_spaces;
using text::starts_with_folded;

// "HTTP/1.0 200 OK": the number after the first space.
std::int32_t status_of(std::string_view line) {
    if (!starts_with_folded(line, STATUS_PREFIX)) {
        return NO_STATUS;
    }

    const std::size_t space = line.find(' ');
    if (space == std::string_view::npos) {
        return NO_STATUS;
    }

    const std::string_view digits = skip_spaces(line.substr(space));
    std::int32_t status = 0;
    std::size_t count = 0;
    while (count < digits.size() && count < STATUS_DIGITS && is_digit(digits[count])) {
        status = status * DECIMAL_BASE + (digits[count] - '0');
        ++count;
    }

    return count == 0 ? NO_STATUS : status;
}

// A header value, with the extra ": " the WormNET servers put before it.
std::string header_value(std::string_view rest) {
    rest = skip_spaces(rest);

    if (rest.starts_with(':')) {
        rest = skip_spaces(rest.substr(1));
    }

    return std::string(rest);
}

std::optional<Cookie> cookie_of(std::string_view text) {
    text = skip_spaces(text);
    const std::size_t equals = text.find('=');
    if (equals == std::string_view::npos) {
        return std::nullopt;
    }

    const std::string_view value = text.substr(equals + 1);
    return Cookie{std::string(text.substr(0, equals)), std::string(value.substr(0, value.find(';')))};
}

void read_header(Response& response, std::string_view line) {
    if (starts_with_folded(line, COOKIE_HEADER)) {
        if (const auto cookie = cookie_of(line.substr(COOKIE_HEADER.size()))) {
            response.cookies.push_back(*cookie);
        }

        return;
    }

    for (const std::string_view name : ERROR_HEADERS) {
        if (starts_with_folded(line, name)) {
            response.error = header_value(line.substr(name.size()));
            return;
        }
    }

    if (starts_with_folded(line, INFORMATION_HEADER)) {
        response.information = header_value(line.substr(INFORMATION_HEADER.size()));
    } else if (starts_with_folded(line, GAME_ID_HEADER)) {
        response.game_id = header_value(line.substr(GAME_ID_HEADER.size()));
    } else if (starts_with_folded(line, USER_ID_HEADER)) {
        response.user_id = header_value(line.substr(USER_ID_HEADER.size()));
    } else if (starts_with_folded(line, PLAYER_LEVEL_HEADER)) {
        response.player_level = header_value(line.substr(PLAYER_LEVEL_HEADER.size()));
    }
}

bool is_hex_digit(char letter) {
    return is_digit(letter) || (letter >= 'A' && letter <= 'F') || (letter >= 'a' && letter <= 'f');
}

// The byte the game's name encoding sends as "%XX": the byte's own value or
// the one it stands for; none when it goes raw.
std::optional<std::uint8_t> escaped(std::string_view name, std::size_t at) {
    const auto byte = static_cast<std::uint8_t>(name[at]);

    switch (name[at]) {
    case '"':
        return std::uint8_t{0x10};
    case '&':
        return std::uint8_t{0x11};
    case '\'':
        return std::uint8_t{0x12};
    case '<':
        return std::uint8_t{0x13};
    case '>':
        return std::uint8_t{0x14};
    case '\\':
        return std::uint8_t{0x15};
    case '#':
    case '+':
        return byte;
    case '%':
        // Raw unless the next two bytes are hex digits (looked at, not taken).
        if (at + 2 < name.size() && is_hex_digit(name[at + 1]) && is_hex_digit(name[at + 2])) {
            return byte;
        }

        return std::nullopt;
    default:
        if (byte < FIRST_PRINTABLE) {
            return byte;
        }

        return std::nullopt;
    }
}

}  // namespace

std::string_view edition_suffix(Edition edition) { return EDITION_SUFFIXES.at(static_cast<std::size_t>(edition)); }

std::string request_text(std::string_view host, std::uint16_t port, std::string_view path, Edition edition,
                         std::span<const Cookie> cookies, const SessionHeaders& headers) {
    std::string request = std::format("GET Http://{}:{}{}{} HTTP/1.0\r\n", host, port, SCRIPT_ROOT, path);
    request += std::format("User-Agent: {}{}\r\n", USER_AGENT, edition_suffix(edition));
    request += "Pragma: No-Cache\r\n";

    if (!cookies.empty()) {
        request += "Cookie: ";

        for (std::size_t index = 0; index < cookies.size(); ++index) {
            if (index != 0) {
                request += "; ";
            }

            request += std::format("{}={}", cookies[index].name, cookies[index].value);
        }

        request += "\r\n";
    }

    const std::string user_level = kept_header_value(headers.user_level);
    if (!user_level.empty()) {
        request += std::format("UserLevel: {}\r\n", user_level);
    }

    const std::string user_server_ident = kept_header_value(headers.user_server_ident);
    if (!user_server_ident.empty()) {
        request += std::format("UserServerIdent: {}\r\n", user_server_ident);
    }

    request += "\r\n";
    return request;
}

std::string login_path() { return "Login.asp?UserName=&Password=&IPAddress="; }

std::string request_channel_scheme_path(std::string_view channel) {
    if (channel.starts_with('#')) {
        channel.remove_prefix(1);
    }

    return std::format("RequestChannelScheme.asp?Channel={}", channel);
}

std::string game_list_path(std::string_view channel) {
    if (channel.starts_with('#')) {
        channel.remove_prefix(1);
    }

    return std::format("GameList.asp?Channel={}", channel);
}

std::string encode_game_name(std::string_view name) {
    name = name.substr(0, name.find('\0'));
    std::string encoded;
    encoded.reserve(name.size() * 3);

    for (std::size_t at = 0; at < name.size(); ++at) {
        if (name[at] == ' ') {
            encoded += static_cast<char>(NO_BREAK_SPACE);
            continue;
        }

        const std::optional<std::uint8_t> value = escaped(name, at);
        if (!value) {
            encoded += name[at];
            continue;
        }

        encoded += '%';
        encoded += HEX_DIGITS[static_cast<std::size_t>(*value >> NIBBLE_BITS)];
        encoded += HEX_DIGITS[static_cast<std::size_t>(*value & NIBBLE_MASK)];
    }

    return encoded;
}

std::string create_game_path(const CreateGame& game) {
    std::string path = std::format("Game.asp?Cmd=Create&Name={}", encode_game_name(game.name));

    if (game.port == DEFAULT_GAME_PORT) {
        path += std::format("&HostIP={}", game.address);
    } else {
        path += std::format("&HostIP={}:{}", game.address, game.port);
    }

    path += std::format("&Nick={}", game.nick);

    if (game.password) {
        path += "&Pwd=1";
    }

    std::string_view channel = game.channel;
    if (channel.starts_with('#')) {
        channel.remove_prefix(1);
    }

    path += std::format("&Chan={}&Loc={}&Type={}", channel, game.loc, game_type_value(game.country));
    return path;
}

std::string close_game_path(const CloseGame& game) {
    return std::format("Game.asp?Cmd=Close&GameID={}&Name={}&HostID={}&GuestID={}&GameType={}", game.game_id,
                       encode_game_name(game.name), game.host_id, game.guest_id, game.game_type);
}

std::string failed_game_path(std::string_view game_id, std::string_view user_id) {
    return std::format("Game.asp?Cmd=Failed&GameID={}&UserID={}", game_id, user_id);
}

std::int32_t game_type_value(std::uint16_t country) { return GAME_TYPE_BASE + country; }

std::uint16_t country_word(std::string_view code) {
    if (code.size() != ISO2_LENGTH || !is_ascii_letter(code[0]) || !is_ascii_letter(code[1])) {
        return 0;
    }

    const auto upper = [](char letter) { return letter >= 'a' ? static_cast<char>(letter - 'a' + 'A') : letter; };
    return packed_country(upper(code[0]), upper(code[1]));
}

std::int32_t country_flag_index(std::string_view code) {
    const std::uint16_t word = country_word(code);
    const auto found = std::ranges::find(CLASSIC_COUNTRY_FLAGS, word, &CountryFlag::word);
    return found != CLASSIC_COUNTRY_FLAGS.end() ? found->index : LAST_LISTED_FLAG;
}

std::int32_t flag_index(std::int32_t flag) {
    if (flag >= FIRST_UNLISTED_FLAG || flag == 0) {
        return -1;
    }

    if (flag >= 1 && flag <= LAST_LISTED_FLAG) {
        return flag - 1;
    }

    return LAST_LISTED_FLAG;
}

bool listable_address(std::string_view address) {
    return std::ranges::find(UNLISTABLE_ADDRESSES, address) == UNLISTABLE_ADDRESSES.end();
}

std::string kept_id(std::string_view id) {
    id = id.substr(0, id.find('\0'));
    return id.size() >= ID_CAPACITY ? std::string() : std::string(id);
}

std::string kept_header_value(std::string_view value) {
    value = value.substr(0, value.find('\0'));
    if (value.size() >= ID_CAPACITY) {
        return {};
    }

    std::string safe;
    safe.reserve(value.size());

    for (const char byte : value) {
        if (static_cast<std::uint8_t>(byte) >= FIRST_PRINTABLE) {
            safe.push_back(byte);
        }
    }

    return safe;
}

Response parse_response(std::span<const std::uint8_t> bytes) {
    const std::string_view whole = text::as_text(bytes);
    Response response;
    std::size_t position = 0;
    bool first = true;

    while (position < whole.size()) {
        const std::size_t end = whole.find('\n', position);
        std::string_view line =
            whole.substr(position, end == std::string_view::npos ? whole.size() - position : end - position);
        position = end == std::string_view::npos ? whole.size() : end + 1;

        if (line.ends_with('\r')) {
            line.remove_suffix(1);
        }

        if (line.empty()) {
            response.body = std::string(whole.substr(position));
            return response;
        }

        if (first) {
            response.status = status_of(line);
            first = false;
            continue;
        }

        read_header(response, line);
    }

    return response;
}

void store_cookie(std::vector<Cookie>& jar, const Cookie& cookie) {
    const auto stored = std::ranges::find(jar, cookie.name, &Cookie::name);
    if (stored != jar.end()) {
        stored->value = cookie.value;
        return;
    }

    jar.push_back(cookie);
}

}  // namespace wh::protocol::wormnet::http
