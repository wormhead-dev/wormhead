// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::commands. The first three bytes pick the
// protocol version, format version, whether WORMHEAD's own commands are in the
// stream, and its mode; the rest decodes as a
// command stream, and every command that decodes is encoded again and
// decoded from its own encoding. Checks: no crash or sanitizer report,
// results inside the input, and encode-decode stability in the current layout.
#include <wh/protocol/commands.hh>

#include <array>
#include <cstdint>
#include <exception>
#include <span>

namespace commands = wh::protocol::commands;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size < 3) {
        return 0;
    }

    static constexpr std::int32_t PROTOCOLS[] = {-7, -2, -1, 0, 2, 3, 0x11, 0x1D, 0x79, 500};
    static constexpr std::int32_t MODES[] = {-3, -2, -1, 0, 1, 5};
    const commands::Stream stream{.mode = MODES[data[2] % std::size(MODES)],
                                  .protocol_version = PROTOCOLS[data[0] % std::size(PROTOCOLS)],
                                  .format_version = data[1] % 0x16,
                                  .wormhead_commands = data[1] >= 0x80};
    std::span<const std::uint8_t> rest(data + 3, size - 3);
    std::array<std::uint8_t, 4096> encoded{};
    while (!rest.empty()) {
        const auto decoded = commands::decode(rest, stream);
        if (!decoded) {
            break;
        }

        require(decoded->size > 0 && decoded->size <= rest.size());
        require(decoded->command.payload_size <= commands::Payload::CAPACITY);
        const auto length = commands::encode(decoded->command, stream, encoded);
        if (length && stream.format_version >= 0x11) {
            const auto again = commands::decode(std::span(encoded).first(*length), stream);
            require(again && again->size == *length);
        }

        rest = rest.subspan(decoded->size);
    }

    return 0;
}
