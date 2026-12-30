// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/recording.hh>

#include <wire_ids.hh>

#include <wh/protocol/wagame.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace wh::match_engine {

protocol::commands::Stream recording_stream(std::int32_t logic_version, std::uint16_t container_format) {
    return protocol::commands::Stream{.mode = protocol::commands::REPLAY_FILE_MODE,
                                      .protocol_version = logic_version,
                                      .format_version = container_format};
}

protocol::commands::Command wire_command(const sim::Command& command) {
    protocol::commands::Command wire;
    wire.id = wire_id(command.id);
    wire.payload_size = static_cast<std::uint32_t>(command.size);

    // Only the words the protocol's payload holds (0x408 bytes).
    const std::size_t words = std::min(command.payload.size(), protocol::commands::Payload::CAPACITY / 4);
    std::size_t index = 0;
    for (const std::int32_t word : std::span(command.payload).first(words)) {
        wire.payload.set_word(index++, word);
    }

    return wire;
}

std::expected<std::vector<std::uint8_t>, protocol::wagame::BodyEncodeError> encode_recording(
    std::span<const sim::Command> recorded, const protocol::commands::Stream& stream) {
    std::vector<protocol::wagame::RecordedCommand> wire;
    wire.reserve(recorded.size());

    for (const sim::Command& command : recorded) {
        if (!has_wire_id(command.id)) {
            return std::unexpected(protocol::wagame::BodyEncodeError{
                .error = protocol::commands::EncodeError::NOT_CARRIED, .index = wire.size()});
        }

        wire.push_back({.command = wire_command(command)});
    }

    return protocol::wagame::encode_body(wire, stream);
}

std::expected<std::vector<std::uint8_t>, RecordingError> write_recording(const protocol::wagame::Header& header,
                                                                         std::span<const std::uint8_t> map_descriptor,
                                                                         std::span<const sim::Command> recorded,
                                                                         std::span<const std::uint8_t> wormhead_rules) {
    auto chunk = protocol::wagame::write_header(header);
    if (!chunk) {
        return std::unexpected(chunk.error());
    }

    auto body = encode_recording(recorded, recording_stream(header.prefix.logic_version, header.container_format));
    if (!body) {
        return std::unexpected(body.error());
    }

    return protocol::wagame::write({
        .container_format = header.container_format,
        .map_descriptor = {map_descriptor.begin(), map_descriptor.end()},
        .header = std::move(chunk).value(),
        .wormhead_rules = {wormhead_rules.begin(), wormhead_rules.end()},
        .body = std::move(body).value(),
    });
}

}  // namespace wh::match_engine
