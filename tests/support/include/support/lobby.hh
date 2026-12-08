// SPDX-License-Identifier: GPL-3.0-or-later
// Helpers for the lobby tests and fuzz targets: the schemes a client is given,
// version blobs written by hand, and framing.
#pragma once

#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/messages.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace wh::protocol::test {

// Built-ins 1-17 are their index in every byte; the extended options'
// defaults are 0xEE; validity is the test's to set.
class FakeSchemes : public lobby::SchemeSource {
public:
    static constexpr std::uint8_t DEFAULT_EXTENDED_BYTE = 0xEE;

    [[nodiscard]] std::optional<lobby::SchemeBody> builtin(std::int32_t index) const override {
        constexpr std::int32_t LAST_BUILTIN = 17;

        if (index < 1 || index > LAST_BUILTIN) {
            return std::nullopt;
        }

        lobby::SchemeBody body{};
        body.fill(static_cast<std::uint8_t>(index));
        return body;
    }

    [[nodiscard]] std::array<std::uint8_t, lobby::SCHEME_EXTENDED_SIZE> default_extended() const override {
        std::array<std::uint8_t, lobby::SCHEME_EXTENDED_SIZE> options{};
        options.fill(DEFAULT_EXTENDED_BYTE);
        return options;
    }

    [[nodiscard]] bool extended_valid(const lobby::SchemeBody& /*body*/) const override { return valid; }

    bool valid = true;
};

// A version blob of `records` after the magic, its zeros chained as WA.exe
// chains them.
inline lobby::VersionBlob chained_blob(std::span<const std::uint8_t> records) {
    constexpr std::size_t RECORDS_AT = 5;
    constexpr std::size_t CHAIN_AT = 4;
    lobby::VersionBlob blob{};
    const std::array<std::uint8_t, 4> magic{0x5E, 0xE1, 0x7E, 0x69};
    std::ranges::copy(magic, blob.begin());
    std::ranges::copy(records, blob.begin() + RECORDS_AT);
    const std::size_t end = RECORDS_AT + records.size();
    std::size_t link = CHAIN_AT;
    for (std::size_t at = link + 1; at <= end; ++at) {
        if (blob[at] == 0) {
            blob[link] = static_cast<std::uint8_t>(at - link);
            link = at;
        }
    }

    return blob;
}

// A map of the map library as a generated map's descriptor carries it: the
// name, zeros after it, and the flag in the last byte set.
inline lobby::MapBytes map_name(std::string_view name) { return lobby::named_map(name, true); }

inline std::vector<std::uint8_t> framed(std::span<const std::uint8_t> message) {
    return framing::frame(framing::Channel::LOBBY, message);
}

// The lobby messages in a stream of frames.
inline std::vector<std::vector<std::uint8_t>> messages_of(std::span<const std::uint8_t> stream) {
    framing::Receiver receiver(framing::Channel::LOBBY);
    receiver.push(stream);
    std::vector<std::vector<std::uint8_t>> messages;

    for (auto message = receiver.receive(lobby::MAX_MESSAGE_SIZE); message;
         message = receiver.receive(lobby::MAX_MESSAGE_SIZE)) {
        messages.push_back(*message);
    }

    return messages;
}

}  // namespace wh::protocol::test
