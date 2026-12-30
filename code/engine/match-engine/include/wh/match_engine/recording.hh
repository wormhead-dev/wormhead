// SPDX-License-Identifier: GPL-3.0-or-later
// The recording of a live match as a .WAgame holds it: the commands
// Engine::take_recorded gives, encoded as WA.exe writes its recording's queue
// (at the match's logic version, in stream -1), after what WA.exe writes
// first: the map descriptor and the header chunk
// (wh::match_setup::header_from_request builds the header).
//
// Not yet WA.exe's: in one of its recording modes WA.exe writes stream -3,
// which carries command 0 too; the recording is always written in -1.
#pragma once

#include <wh/protocol/commands.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/command.hh>

#include <cstdint>
#include <expected>
#include <span>
#include <variant>
#include <vector>

namespace wh::match_engine {

// The stream a match recorded at `logic_version` is written in, in a file of
// `container_format`: WORMHEAD's own alone carries the commands of its rounds.
[[nodiscard]] protocol::commands::Stream recording_stream(
    std::int32_t logic_version, std::uint16_t container_format = protocol::wagame::NEWEST_FORMAT);

// `command` as the protocol carries it: its opcode, its words and its size. A
// command longer than the protocol's payload keeps the words that fit. One of
// WORMHEAD's own that has no opcode is not for a stream.
[[nodiscard]] protocol::commands::Command wire_command(const sim::Command& command);

// The body bytes of `recorded`, in order; a command the stream does not carry
// is left out, as WA.exe leaves it out. A carried command whose payload cannot
// be written (a text without its terminator) refuses the body, at its place,
// and so does a command of WORMHEAD's own that has no opcode (NOT_CARRIED): the
// match would play back without it as another one.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, protocol::wagame::BodyEncodeError> encode_recording(
    std::span<const sim::Command> recorded, const protocol::commands::Stream& stream);

// Why write_recording refused the file: its header, or the body.
using RecordingError = std::variant<protocol::wagame::HeaderWriteError, protocol::wagame::BodyEncodeError>;

// The whole file: "WA", the header's container format, `map_descriptor` (for
// a map the screen built, data\current.thm's bytes), the header chunk and the
// body of `recorded` in the header's logic version. In WORMHEAD's own format
// `wormhead_rules`, the match's rules block, goes before the body. A header
// write_header refuses is refused, and so is a body encode_recording refuses.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, RecordingError> write_recording(
    const protocol::wagame::Header& header, std::span<const std::uint8_t> map_descriptor,
    std::span<const sim::Command> recorded, std::span<const std::uint8_t> wormhead_rules = {});

}  // namespace wh::match_engine
