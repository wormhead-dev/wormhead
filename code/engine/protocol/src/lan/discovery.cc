// SPDX-License-Identifier: GPL-3.0-or-later
// The LAN list's query and a host's answer, read as the LAN list reads it.
#include <wh/protocol/lan/discovery.hh>

#include <wh/protocol/bytes.hh>

#include <algorithm>
#include <format>
#include <iterator>

namespace wh::protocol::lan {

namespace {

constexpr std::size_t OPCODE_AT = 4;
constexpr std::size_t NAME_AT = 8;
constexpr std::size_t HOST_AT = 88;
constexpr std::size_t PASSWORD_AT = 118;
constexpr std::size_t JOINABLE_AT = 119;
constexpr std::size_t PORT_AT = 120;
constexpr std::size_t SESSION_GUID_AT = 124;
constexpr std::size_t APPLICATION_GUID_AT = 140;
// The default game name's longest.
constexpr std::size_t DEFAULT_NAME_SIZE = 20;

// The C string at the start of `field`, when a zero ends it there.
std::expected<std::string, GameError> field_text(std::span<const std::uint8_t> field) {
    const auto end = std::ranges::find(field, std::uint8_t{0});
    if (end == field.end()) {
        return std::unexpected(GameError::BAD_TEXT);
    }

    std::string text;
    std::ranges::transform(field.begin(), end, std::back_inserter(text),
                           [](std::uint8_t letter) { return static_cast<char>(letter); });
    return text;
}

// strncpy, leaving the field's last byte zero.
void put_text(std::span<std::uint8_t> field, std::string_view text) {
    const auto length = std::min(text.size(), field.size() - 1);
    std::ranges::transform(text.substr(0, length), field.begin(),
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
}

}  // namespace

std::array<std::uint8_t, QUERY_SIZE> query() {
    std::array<std::uint8_t, QUERY_SIZE> bytes{};
    ByteWriter out(bytes);
    out.u32(QUERY_SIZE);
    out.u16(static_cast<std::uint16_t>(Opcode::QUERY));
    return bytes;
}

// A host's answer (opcode 2000), its GUID and its fields
std::expected<Game, GameError> read_game(std::span<const std::uint8_t> datagram) {
    if (datagram.size() < GAME_SIZE) {
        return std::unexpected(GameError::TOO_SHORT);
    }

    if (ByteReader(datagram.subspan(OPCODE_AT)).u16() != static_cast<std::uint16_t>(Opcode::GAME)) {
        return std::unexpected(GameError::NOT_A_GAME);
    }

    if (!std::ranges::equal(datagram.subspan(APPLICATION_GUID_AT, APPLICATION_GUID.size()), APPLICATION_GUID)) {
        return std::unexpected(GameError::OTHER_GAME);
    }

    auto name = field_text(datagram.subspan(NAME_AT, GAME_NAME_SIZE));
    auto host = field_text(datagram.subspan(HOST_AT, HOST_NAME_SIZE));
    if (!name || !host) {
        return std::unexpected(GameError::BAD_TEXT);
    }

    return Game{.name = std::move(*name),
                .host = std::move(*host),
                .password = datagram[PASSWORD_AT] != 0,
                .joinable = datagram[JOINABLE_AT] == 1,
                .port = ByteReader(datagram.subspan(PORT_AT)).u16()};
}

std::vector<std::uint8_t> game_answer(const Game& game) {
    std::vector<std::uint8_t> bytes(GAME_SIZE);
    ByteWriter(std::span(bytes).subspan(OPCODE_AT)).u16(static_cast<std::uint16_t>(Opcode::GAME));
    put_text(std::span(bytes).subspan(NAME_AT, GAME_NAME_SIZE), game.name);
    put_text(std::span(bytes).subspan(HOST_AT, HOST_NAME_SIZE), game.host);
    bytes[PASSWORD_AT] = game.password ? 1 : 0;
    bytes[JOINABLE_AT] = game.joinable ? 1 : 0;
    ByteWriter(std::span(bytes).subspan(PORT_AT)).u16(game.port);
    std::ranges::copy(SESSION_GUID, bytes.begin() + SESSION_GUID_AT);
    std::ranges::copy(APPLICATION_GUID, bytes.begin() + APPLICATION_GUID_AT);
    return bytes;
}

// The host's discovery socket's read
bool HostDiscovery::asks_for_record(std::span<const std::uint8_t> datagram) {
    const std::size_t read = std::min(datagram.size(), buffer_.size());
    std::ranges::copy(datagram.first(read), buffer_.begin());

    if (datagram.size() > buffer_.size()) {
        return false;
    }

    return ByteReader(std::span(buffer_).subspan(OPCODE_AT)).u16() == static_cast<std::uint16_t>(Opcode::QUERY);
}

// "%s %02d:%02d", then Left(20) when longer than 20.
std::string default_game_name(std::string_view nick, std::int32_t hour, std::int32_t minute) {
    std::string name = std::format("{} {:02}:{:02}", nick, hour, minute);
    if (name.size() > DEFAULT_NAME_SIZE) {
        name.resize(DEFAULT_NAME_SIZE);
    }

    return name;
}

}  // namespace wh::protocol::lan
