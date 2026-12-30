// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::wagame's header reader and writer. Each
// input is a container format (one byte), a change (one byte, see
// tests/support/include/support/header_mutations.hh) and a header chunk. Checks: no crash or
// sanitizer report; a container format other than 2 to 21 is refused with its
// own error; a chunk that reads writes back to the same bytes and reads again
// to the same header, keeps every byte it did not read as trailing bytes, has
// a team and the setup its body kind calls for; a chunk that fails gives one
// of WA.exe's two results, -2 or -3; and the header with the change applied
// is refused by write_header, or written as bytes that read back as it or
// fail, never as another header.
#include <wh/protocol/wagame_header.hh>

#include <support/header_mutations.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>
#include <variant>
#include <vector>

namespace wagame = wh::protocol::wagame;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

constexpr std::uint16_t FIRST_CHUNK_FORMAT = 2;

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    if (input.size() < 2) {
        return 0;
    }

    const std::uint16_t format = input[0];
    const std::size_t change = input[1];
    const auto chunk = input.subspan(2);
    const auto header = wagame::parse_header(chunk, format);
    if (format < FIRST_CHUNK_FORMAT || format > wagame::WORMHEAD_FORMAT) {
        const auto refused = format == wagame::STRUCT_DUMP_FORMAT ? wagame::HeaderError::CONTAINER_FORMAT_UNSUPPORTED
                                                                  : wagame::HeaderError::CONTAINER_FORMAT_OUT_OF_RANGE;
        require(!header && header.error() == refused);
        return 0;
    }

    if (!header) {
        const std::int32_t result = wagame::original_result(header.error());
        require(result == -2 || result == -3);
        return 0;
    }

    require(header->container_format == format);
    require(header->prefix.size <= chunk.size());
    require(header->trailing.size() <= chunk.size() - header->prefix.size);
    require(std::ranges::equal(header->trailing, chunk.last(header->trailing.size())));
    require(std::ranges::any_of(header->teams, [](const auto& team) { return team.has_value(); }));
    require(std::holds_alternative<wagame::MatchSetup>(header->setup) ==
            (header->prefix.kind == wagame::BodyKind::MATCH));

    const auto written = wagame::write_header(*header);
    require(written.has_value() && std::ranges::equal(*written, chunk));
    const auto again = wagame::parse_header(*written, format);
    require(again.has_value() && *again == *header);

    const wagame::Header changed = wh::protocol::test::mutated(*header, change);
    const auto rewritten = wagame::write_header(changed);
    if (rewritten) {
        const auto reread = wagame::parse_header(*rewritten, format);
        require(!reread || *reread == changed);
    }

    return 0;
}
