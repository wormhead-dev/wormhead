// SPDX-License-Identifier: GPL-3.0-or-later
// The .WAgame container: the layout WA.exe writes when it records and reads
// when it plays, and the command stream it plays back.
#include <wh/protocol/wagame.hh>

#include <wh/protocol/bytes.hh>

#include <algorithm>
#include <array>
#include <iterator>
#include <optional>
#include <span>
#include <utility>

namespace wh::protocol::wagame {

namespace {

enum class BlockError : std::uint8_t {
    TRUNCATED,
    EMPTY
};

// A u32 size and that many bytes. WA.exe reads the bytes with fread(buf,
// size, 1), which returns 0 for a size of 0, so an empty block fails.
std::expected<std::span<const std::uint8_t>, BlockError> sized_block(ByteReader& in) {
    if (!in.has(4)) {
        return std::unexpected(BlockError::TRUNCATED);
    }

    const std::uint32_t size = in.u32();
    if (!in.has(size)) {
        return std::unexpected(BlockError::TRUNCATED);
    }

    if (size == 0) {
        return std::unexpected(BlockError::EMPTY);
    }

    return in.take(size);
}

void put_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value));
    out.push_back(static_cast<std::uint8_t>(value >> 8));
}

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    put_u16(out, static_cast<std::uint16_t>(value));
    put_u16(out, static_cast<std::uint16_t>(value >> 16));
}

void put_block(std::vector<std::uint8_t>& out, std::span<const std::uint8_t> block) {
    put_u32(out, static_cast<std::uint32_t>(block.size()));
    out.insert(out.end(), block.begin(), block.end());
}

// The fields of WORMHEAD's part before its rules: the logic version, the
// network mark and the size of the rules.
constexpr std::size_t WORMHEAD_FIELDS_SIZE = 9;

std::optional<WormheadPart> read_wormhead_part(ByteReader& in) {
    const auto block = sized_block(in);
    if (!block) {
        return std::nullopt;
    }

    ByteReader fields(*block);
    if (!fields.has(WORMHEAD_FIELDS_SIZE)) {
        return std::nullopt;
    }

    const auto logic_version = static_cast<std::int32_t>(fields.u32());
    const std::uint8_t online = fields.u8();
    const auto rules = sized_block(fields);
    if (online > 1 || !rules) {
        return std::nullopt;
    }

    const auto trailing = fields.rest();
    return WormheadPart{.logic_version = logic_version,
                        .online = online != 0,
                        .rules = {rules->begin(), rules->end()},
                        .trailing = {trailing.begin(), trailing.end()}};
}

void put_wormhead_part(std::vector<std::uint8_t>& out, const WormheadPart& part) {
    std::vector<std::uint8_t> fields;
    put_u32(fields, static_cast<std::uint32_t>(part.logic_version));
    fields.push_back(part.online ? std::uint8_t{1} : std::uint8_t{0});
    put_block(fields, part.rules);
    fields.insert(fields.end(), part.trailing.begin(), part.trailing.end());
    put_block(out, fields);
}

// The container formats whose header prefix has each field.
constexpr bool counts_as_online(std::uint16_t format) { return format >= 8; }  // until the online byte says

constexpr bool has_frame_counter(std::uint16_t format) { return format >= 10; }

constexpr bool has_peer_count(std::uint16_t format) { return format >= 12 && format <= 17; }

constexpr bool has_online_byte(std::uint16_t format) { return format >= 18; }

constexpr bool has_trailing_time(std::uint16_t format) { return format >= 7 && format <= 9; }

class PrefixReader {
public:
    explicit PrefixReader(std::span<const std::uint8_t> header) : in_(header) {}

    std::expected<std::uint8_t, HeaderError> u8() {
        if (!in_.has(1)) {
            return std::unexpected(HeaderError::TRUNCATED);
        }

        return in_.u8();
    }

    std::expected<std::uint16_t, HeaderError> u16() {
        if (!in_.has(2)) {
            return std::unexpected(HeaderError::TRUNCATED);
        }

        return in_.u16();
    }

    std::expected<std::uint32_t, HeaderError> u32() {
        if (!in_.has(4)) {
            return std::unexpected(HeaderError::TRUNCATED);
        }

        return in_.u32();
    }

    // A byte WA.exe range-checks as a signed char, so 0x80 to 0xFF fail every
    // range starting at 0.
    std::expected<std::uint8_t, HeaderError> s8_up_to(std::uint8_t highest, HeaderError error) {
        const auto value = u8();
        if (!value) {
            return value;
        }

        if (*value > highest) {
            return std::unexpected(error);
        }

        return value;
    }

    [[nodiscard]] std::size_t position() const { return in_.position(); }

private:
    ByteReader in_;
};

// The peer byte of formats 12 and up.
std::expected<void, HeaderError> read_peers(PrefixReader& in, std::uint16_t format, HeaderSummary& summary) {
    if (has_peer_count(format)) {
        const auto peers = in.s8_up_to(2, HeaderError::PEER_COUNT_OUT_OF_RANGE);
        if (!peers) {
            return std::unexpected(peers.error());
        }

        summary.peers = *peers;
    } else if (has_online_byte(format)) {
        const auto online = in.s8_up_to(3, HeaderError::PEER_COUNT_OUT_OF_RANGE);
        if (!online) {
            return std::unexpected(online.error());
        }

        summary.recorded_online = *online != 0;
        summary.peers = *online >= 2 ? static_cast<std::uint8_t>(*online - 1) : std::uint8_t{0};
    }

    return {};
}

// The online byte holds offline as 0 and online as peers + 1, so offline
// peers and 255 online peers (0 again) have no byte.
bool online_byte_holds(const HeaderSummary& summary) {
    if (summary.peers == 0) {
        return true;
    }

    return summary.recorded_online && summary.peers != 0xFF;
}

// Formats 7 to 9 write the CREATION record's time and no kind; from 10 the
// reader stops at the first CREATION record.
bool times_hold(std::span<const TimeRecord> times, std::uint16_t format) {
    if (has_trailing_time(format)) {
        return times.size() == 1 && times.front().kind == TimestampKind::CREATION;
    }

    if (!has_frame_counter(format)) {
        return times.empty();
    }

    const auto creation = std::ranges::find(times, TimestampKind::CREATION, &TimeRecord::kind);
    return creation != times.end() && std::next(creation) == times.end();
}

// Whether the container format's prefix holds the summary as it is, so that
// summarize reads the bytes written for it as the same summary.
bool prefix_holds(const HeaderSummary& summary, std::uint16_t format) {
    if (!has_frame_counter(format) && summary.format_version != format) {
        return false;
    }

    if (has_online_byte(format)) {
        if (!online_byte_holds(summary)) {
            return false;
        }
    } else if (summary.recorded_online != counts_as_online(format) || (!has_peer_count(format) && summary.peers != 0)) {
        return false;
    }

    return times_hold(summary.times, format);
}

// The time records of formats 10 and up, up to and including the first
// CREATION; WA.exe keeps them in a deque, newest first.
std::expected<void, HeaderError> read_times(PrefixReader& in, HeaderSummary& summary) {
    TimeRecord record;

    do {
        const auto time = in.u32();
        if (!time) {
            return std::unexpected(time.error());
        }

        const auto kind = in.u8();
        if (!kind) {
            return std::unexpected(kind.error());
        }

        if (*kind > static_cast<std::uint8_t>(TimestampKind::UNDO)) {
            return std::unexpected(HeaderError::TIMESTAMP_KIND_OUT_OF_RANGE);
        }

        record = {*time, static_cast<TimestampKind>(*kind)};
        summary.times.push_back(record);
    } while (record.kind != TimestampKind::CREATION);
    return {};
}

// What follows the container format in a file.
std::expected<File, ParseError> read_blocks(ByteReader& in, std::uint16_t format) {
    const auto descriptor = sized_block(in);
    if (!descriptor) {
        return std::unexpected(descriptor.error() == BlockError::EMPTY ? ParseError::EMPTY_DESCRIPTOR
                                                                       : ParseError::TRUNCATED_DESCRIPTOR);
    }

    if (format == STRUCT_DUMP_FORMAT) {
        return std::unexpected(ParseError::UNSUPPORTED_FORMAT);
    }

    const auto header = sized_block(in);
    if (!header) {
        return std::unexpected(header.error() == BlockError::EMPTY ? ParseError::EMPTY_HEADER
                                                                   : ParseError::TRUNCATED_HEADER);
    }

    std::optional<WormheadPart> wormhead;
    if (format == WORMHEAD_FORMAT) {
        wormhead = read_wormhead_part(in);
        if (!wormhead) {
            return std::unexpected(ParseError::DAMAGED_WORMHEAD_FILE);
        }
    }

    const auto body = in.rest();
    return File{.container_format = format,
                .map_descriptor = {descriptor->begin(), descriptor->end()},
                .header = {header->begin(), header->end()},
                .wormhead = std::move(wormhead),
                .body = {body.begin(), body.end()}};
}

}  // namespace

std::expected<File, ParseError> parse(std::span<const std::uint8_t> bytes) {
    ByteReader in(bytes);
    if (!in.has(4) || in.u16() != MAGIC) {
        return std::unexpected(ParseError::BAD_MAGIC);
    }

    const std::uint16_t format = in.u16();
    if (format != WORMHEAD_FORMAT && (format < STRUCT_DUMP_FORMAT || format > NEWEST_FORMAT)) {
        return std::unexpected(ParseError::BAD_FORMAT);
    }

    auto file = read_blocks(in, format);
    if (!file && format == WORMHEAD_FORMAT) {
        // The other errors have WA.exe's values, and WA.exe never reads this far
        // in such a file.
        return std::unexpected(ParseError::DAMAGED_WORMHEAD_FILE);
    }

    return file;
}

std::vector<std::uint8_t> write(const File& file) {
    std::vector<std::uint8_t> out;
    out.reserve(16 + file.map_descriptor.size() + file.header.size() + file.body.size());
    put_u16(out, MAGIC);
    put_u16(out, file.container_format);
    put_block(out, file.map_descriptor);
    put_block(out, file.header);

    if (file.wormhead) {
        put_wormhead_part(out, *file.wormhead);
    }

    out.insert(out.end(), file.body.begin(), file.body.end());
    return out;
}

std::expected<HeaderSummary, HeaderError> summarize(const File& file) {
    auto summary = summarize(file.header, chunk_format(file.container_format));
    if (summary && file.wormhead && summary->recorded_online) {
        return std::unexpected(HeaderError::PEER_COUNT_OUT_OF_RANGE);
    }

    return summary;
}

std::expected<HeaderSummary, HeaderError> summarize(std::span<const std::uint8_t> header,
                                                    std::uint16_t container_format) {
    // WA.exe refuses formats outside 1..20 and reads format 1 without this
    // code.
    if (container_format < STRUCT_DUMP_FORMAT || container_format > NEWEST_FORMAT) {
        return std::unexpected(HeaderError::CONTAINER_FORMAT_OUT_OF_RANGE);
    }

    if (container_format == STRUCT_DUMP_FORMAT) {
        return std::unexpected(HeaderError::CONTAINER_FORMAT_UNSUPPORTED);
    }

    PrefixReader in(header);
    HeaderSummary summary;
    // Formats 8 and up start as online recordings; 18 to 20 say so themselves.
    summary.recorded_online = counts_as_online(container_format);
    summary.format_version = container_format;

    if (has_frame_counter(container_format)) {
        const auto frame_counter = in.u16();
        if (!frame_counter) {
            return std::unexpected(frame_counter.error());
        }

        if (*frame_counter != 0) {
            return std::unexpected(HeaderError::FRAME_COUNTER_NOT_ZERO);
        }

        if (const auto peers = read_peers(in, container_format, summary); !peers) {
            return std::unexpected(peers.error());
        }

        const auto format = in.u16();
        if (!format) {
            return std::unexpected(format.error());
        }

        if (*format == 0 || *format > container_format) {
            return std::unexpected(HeaderError::FORMAT_OUT_OF_RANGE);
        }

        summary.format_version = *format;

        if (const auto times = read_times(in, summary); !times) {
            return std::unexpected(times.error());
        }
    }

    const auto logic_version = in.u32();
    if (!logic_version) {
        return std::unexpected(logic_version.error());
    }

    summary.logic_version = static_cast<std::int32_t>(*logic_version);

    // WA.exe tests (v + 4) <= 504 unsigned.
    if (summary.logic_version < -4 || summary.logic_version > 500) {
        return std::unexpected(HeaderError::LOGIC_VERSION_OUT_OF_RANGE);
    }

    const auto kind = in.u8();
    if (!kind) {
        return std::unexpected(kind.error());
    }

    summary.kind = static_cast<BodyKind>(*kind);
    if (summary.kind < BodyKind::MATCH || summary.kind > BodyKind::MISSION_CONDITION_1_OR_3) {
        return std::unexpected(HeaderError::BODY_KIND_OUT_OF_RANGE);
    }

    if (has_trailing_time(container_format)) {
        const auto time = in.u32();
        if (!time) {
            return std::unexpected(time.error());
        }

        summary.times.push_back({*time, TimestampKind::CREATION});
    }

    summary.size = in.position();
    return summary;
}

std::expected<std::vector<std::uint8_t>, HeaderWriteError> write_prefix(const HeaderSummary& summary,
                                                                        std::uint16_t container_format) {
    if (!prefix_holds(summary, container_format)) {
        return std::unexpected(HeaderWriteError::PREFIX_LAYOUT);
    }

    std::vector<std::uint8_t> out;

    if (has_frame_counter(container_format)) {
        put_u16(out, 0);

        if (has_peer_count(container_format)) {
            out.push_back(summary.peers);
        } else if (has_online_byte(container_format)) {
            out.push_back(summary.recorded_online ? static_cast<std::uint8_t>(summary.peers + 1) : std::uint8_t{0});
        }

        put_u16(out, summary.format_version);

        for (const TimeRecord& record : summary.times) {
            put_u32(out, record.time);
            out.push_back(std::to_underlying(record.kind));
        }
    }

    put_u32(out, static_cast<std::uint32_t>(summary.logic_version));
    out.push_back(std::to_underlying(summary.kind));

    if (has_trailing_time(container_format)) {
        put_u32(out, summary.times.front().time);
    }

    if (out.size() != summary.size) {
        return std::unexpected(HeaderWriteError::PREFIX_SIZE);
    }

    return out;
}

bool engine_runs_frames(std::uint16_t container_format, const HeaderSummary& summary) {
    return summary.recorded_online && !(summary.peers != 0 && container_format >= 13);
}

commands::Stream replay_stream(const File& file, const HeaderSummary& summary) {
    std::int32_t mode = commands::REPLAY_FILE_MODE;

    if (summary.peers != 0) {
        mode = commands::ROUTED_REPLAY_MODE;
    } else if (summary.recorded_online) {
        mode = commands::ONLINE_REPLAY_MODE;
    }

    return commands::Stream{.mode = mode,
                            .protocol_version = summary.logic_version,
                            .format_version = chunk_format(file.container_format),
                            .wormhead_commands = file.wormhead.has_value()};
}

std::expected<std::vector<RecordedCommand>, BodyError> decode_body(std::span<const std::uint8_t> body,
                                                                   const commands::Stream& stream) {
    std::vector<RecordedCommand> recorded;
    std::size_t offset = 0;
    while (offset < body.size()) {
        auto decoded = commands::decode(body.subspan(offset), stream);
        if (!decoded) {
            return std::unexpected(BodyError{decoded.error(), offset});
        }

        recorded.push_back({offset, decoded->command});
        offset += decoded->size;
    }

    return recorded;
}

std::expected<std::vector<std::uint8_t>, BodyEncodeError> encode_body(std::span<const RecordedCommand> recorded,
                                                                      const commands::Stream& stream) {
    std::vector<std::uint8_t> out;
    std::array<std::uint8_t, 0x1000> scratch{};

    for (std::size_t index = 0; index < recorded.size(); ++index) {
        const auto length = commands::encode(recorded[index].command, stream, scratch);
        if (!length) {
            // Any command fits the scratch; only commands the stream does not carry are skipped.
            if (length.error() == commands::EncodeError::NOT_CARRIED) {
                continue;
            }

            return std::unexpected(BodyEncodeError{length.error(), index});
        }

        const auto encoded = std::span(scratch).first(*length);
        out.insert(out.end(), encoded.begin(), encoded.end());
    }

    return out;
}

std::int32_t original_result(ParseError error) {
    switch (error) {
    case ParseError::BAD_FORMAT:
    case ParseError::DAMAGED_WORMHEAD_FILE:
        return -3;
    case ParseError::EMPTY_DESCRIPTOR:
    case ParseError::EMPTY_HEADER:
        return -1;
    case ParseError::UNSUPPORTED_FORMAT:
        return -9;  // what /getscheme returns; playing runs the old build's checks instead
    default:  // ParseError::BAD_MAGIC, TRUNCATED_DESCRIPTOR, TRUNCATED_HEADER
        return -2;
    }
}

std::int32_t original_result(HeaderError error) {
    switch (error) {
    case HeaderError::FRAME_COUNTER_NOT_ZERO:
    case HeaderError::LOGIC_VERSION_OUT_OF_RANGE:
    case HeaderError::UNKNOWN_SCHEME_VERSION:
    case HeaderError::EXTENDED_SCHEME_BEFORE_FORMAT_20:
    case HeaderError::EXTENDED_SCHEME_TOO_LONG:
    case HeaderError::CONTAINER_FORMAT_OUT_OF_RANGE:
        return -3;
    case HeaderError::CONTAINER_FORMAT_UNSUPPORTED:
        return -9;  // as ParseError::UNSUPPORTED_FORMAT
    default:  // HeaderError::TRUNCATED, the other ranges and checks
        return -2;
    }
}

}  // namespace wh::protocol::wagame
