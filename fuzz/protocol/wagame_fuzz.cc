// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::wagame. Each input is a .WAgame file.
// Checks: no crash or sanitizer report; a file that parses writes back to the
// same bytes; a header prefix that reads stays inside the header, ends with
// its CREATION record (from container format 7) and gives a stream in the
// mode its peers and online flag call for, at the container format; a file of
// WORMHEAD's own has its part, with rules, and is never an online recording of
// the original game's; decoded commands follow each other inside the body.
#include <wh/protocol/wagame.hh>

#include <cstdint>
#include <exception>
#include <span>
#include <vector>

namespace wagame = wh::protocol::wagame;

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
    const std::span<const std::uint8_t> input(data, size);
    const auto file = wagame::parse(input);
    if (!file) {
        return 0;
    }

    const std::vector<std::uint8_t> written = wagame::write(*file);
    require(std::vector<std::uint8_t>(input.begin(), input.end()) == written);

    const bool own = file->container_format == wagame::WORMHEAD_FORMAT;
    require(file->wormhead.has_value() == own && (!own || !file->wormhead->rules.empty()));
    const std::uint16_t format = wagame::chunk_format(file->container_format);
    const auto summary = wagame::summarize(*file);
    if (!summary) {
        return 0;
    }

    require(summary->size <= file->header.size());
    require(summary->format_version >= 1 && summary->format_version <= format);
    require(summary->logic_version >= -4 && summary->logic_version <= 500);
    require(summary->kind >= wagame::BodyKind::MATCH && summary->kind <= wagame::BodyKind::MISSION_CONDITION_1_OR_3);
    require(summary->times.empty() == (format < 7));
    require(summary->times.empty() || summary->times.back().kind == wagame::TimestampKind::CREATION);

    require(!own || (!summary->recorded_online && summary->peers == 0));
    const auto stream = wagame::replay_stream(*file, *summary);
    require(stream.format_version == format);
    require(stream.wormhead_commands == own);
    require(stream.mode == (summary->peers != 0 ? -2 : summary->recorded_online ? -3 : -1));
    const auto body = wagame::decode_body(file->body, stream);
    if (!body) {
        return 0;
    }

    std::size_t next_free = 0;

    for (const auto& recorded : *body) {
        require(recorded.offset >= next_free);
        next_free = recorded.offset + 1;
    }

    require(body->empty() || body->back().offset < file->body.size());
    return 0;
}
