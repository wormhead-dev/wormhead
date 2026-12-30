// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wagame on the tracked replays (tests/protocol/dataset): four
// replays WA.exe 3.8.1 recorded (two of logic version 500, one of logic
// version 0 and a header-only one from 2017), each parsed, written back byte
// for byte, decoded and encoded back to the same bytes; on nine replays of the
// replay dataset (WH_REPLAYS_DIR), one of each container format, stream mode
// and kind; on hand-made files and header prefixes, the vectors read from
// WA.exe; and on files of WORMHEAD's own, whole and damaged.
#include <wh/protocol/wagame.hh>

#include <support/bytes_text.hh>
#include <support/datasets.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wagame = wh::protocol::wagame;
namespace commands = wh::protocol::commands;
using Bytes = std::vector<std::uint8_t>;
using wagame::BodyKind;
using wagame::HeaderError;
using wagame::HeaderWriteError;
using wagame::ParseError;
using wagame::TimestampKind;
using wh::protocol::test::hex;
using wh::protocol::test::load;

#ifndef WH_PROTOCOL_DATASET_DIR
#error "WH_PROTOCOL_DATASET_DIR must name the tests/protocol/dataset directory"
#endif
namespace {

struct Recording {
    const char* file;
    std::uint16_t container_format;
    std::int32_t logic_version;
    std::int32_t mode;
    BodyKind kind;
    std::size_t times;
    std::size_t commands;
};

// Recorded by 3.8.1.
constexpr auto LOCAL_REPLAYS = std::to_array<Recording>({
    {"offline-500-long.WAgame", 20, 500, -1, BodyKind::MATCH, 1, 10070},
    {"offline-500-short.WAgame", 20, 500, -1, BodyKind::MATCH, 1, 336},
    {"offline-logic0.WAgame", 20, 0, -1, BodyKind::MATCH, 1, 2598},
    {"offline-2017-header-only.WAgame", 20, 0, -1, BodyKind::MATCH, 1, 0},
});

// The smallest replay of each kind in the replay dataset, and the odd ones.
constexpr auto DATASET_REPLAYS = std::to_array<Recording>({
    {"league-game-10303-1.WAgame", 12, 82, -3, BodyKind::MATCH, 1, 8834},
    {"league-game-52667-1.WAgame", 19, 82, -1, BodyKind::MATCH, 1, 33725},
    {"league-game-116289-1.WAgame", 19, 167, -1, BodyKind::MATCH, 1, 128},
    {"league-game-191287-1.WAgame", 19, 251, -1, BodyKind::MATCH, 1, 30296},
    {"files-file-1314.WAgame", 19, 300, -1, BodyKind::MATCH, 1, 927},
    {"files-file-929.WAgame", 19, 159, -1, BodyKind::MATCH, 839, 18870},
    {"league-game-237237-1.WAgame", 20, 480, -1, BodyKind::MATCH, 1, 43737},
    {"league-game-248783-1.WAgame", 20, 500, -1, BodyKind::MATCH, 1, 19009},
});

void check_recording(const std::string& path, const Recording& recording) {
    INFO(path);
    const Bytes bytes = load(path);
    REQUIRE(bytes.size() > 4);
    const auto file = wagame::parse(bytes);
    REQUIRE(file.has_value());
    CHECK(file.value().container_format == recording.container_format);
    CHECK(wagame::write(file.value()) == bytes);

    const auto summary = wagame::summarize(file.value().header, file.value().container_format);
    REQUIRE(summary.has_value());
    CHECK(summary.value().format_version == recording.container_format);
    CHECK(summary.value().logic_version == recording.logic_version);
    CHECK(summary.value().kind == recording.kind);
    REQUIRE(summary.value().times.size() == recording.times);
    CHECK(summary.value().times.back().kind == TimestampKind::CREATION);

    const auto stream = wagame::replay_stream(file.value(), summary.value());
    CHECK(stream.mode == recording.mode);
    const auto body = wagame::decode_body(file.value().body, stream);
    REQUIRE(body.has_value());
    CHECK(body.value().size() == recording.commands);

    if (recording.container_format == wagame::NEWEST_FORMAT) {  // the only format WA.exe writes
        CHECK(wagame::encode_body(body.value(), stream).value() == file.value().body);
    }
}

// A whole file: 8-byte map descriptor (map kind -1), the header chunk, no body.
Bytes file_with(std::uint16_t format, const Bytes& header) {
    Bytes bytes{'W', 'A', static_cast<std::uint8_t>(format), static_cast<std::uint8_t>(format >> 8), 8, 0, 0, 0};
    bytes.insert(bytes.end(), {0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0});
    const auto size = static_cast<std::uint32_t>(header.size());
    bytes.insert(bytes.end(), {static_cast<std::uint8_t>(size), static_cast<std::uint8_t>(size >> 8), 0, 0});
    bytes.insert(bytes.end(), header.begin(), header.end());
    return bytes;
}

constexpr std::uint32_t RECORDED_AT = 0x5A47E224;  // 24 e2 47 5a

// The stream of a file of WA.exe's `format`.
commands::Stream stream_in(std::uint16_t format, const wagame::HeaderSummary& summary) {
    wagame::File file;
    file.container_format = format;
    return wagame::replay_stream(file, summary);
}

// The prefix of an offline match's header.
constexpr std::string_view OFFLINE_PREFIX = "00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 01";

// A file of WORMHEAD's own: `tail` is what follows the header chunk.
Bytes own_file(std::string_view prefix, std::string_view tail) {
    Bytes bytes = file_with(wagame::WORMHEAD_FORMAT, hex(prefix));
    const Bytes added = hex(tail);
    bytes.insert(bytes.end(), added.begin(), added.end());
    return bytes;
}

}  // namespace

TEST_CASE("every tracked replay reads and writes back byte for byte", "[wagame]") {
    for (const Recording& recording : LOCAL_REPLAYS) {
        check_recording(std::string(WH_PROTOCOL_DATASET_DIR) + "/" + recording.file, recording);
    }
}

TEST_CASE("replays of the replay dataset read in WA.exe's stream modes", "[wagame]") {
    for (const Recording& recording : DATASET_REPLAYS) {
        check_recording((wh::testing::replays() / recording.file).string(), recording);
    }
}

TEST_CASE("a replay with many time records keeps them in file order", "[wagame]") {
    const auto file = wagame::parse(load(wh::testing::replays() / "files-file-929.WAgame"));
    REQUIRE(file.has_value());
    const auto summary = wagame::summarize(file.value().header, file.value().container_format);
    REQUIRE(summary.has_value());
    const auto& times = summary.value().times;
    CHECK(std::count_if(times.begin(), times.end(),
                        [](const wagame::TimeRecord& r) { return r.kind == TimestampKind::REDUB; }) == 25);
    CHECK(std::count_if(times.begin(), times.end(),
                        [](const wagame::TimeRecord& r) { return r.kind == TimestampKind::UNDO; }) == 813);
}

TEST_CASE("header prefixes of every container format family", "[wagame]") {
    SECTION("formats 2 to 6: the logic version and the kind only") {
        const auto summary = wagame::summarize(hex("f4 01 00 00 01"), 6);
        REQUIRE(summary.has_value());
        CHECK(summary.value().format_version == 6);
        CHECK(summary.value().times.empty());
        CHECK(summary.value().logic_version == 500);
        CHECK(summary.value().size == 5);
        CHECK(stream_in(6, summary.value()).mode == commands::REPLAY_FILE_MODE);
    }

    SECTION("formats 7 to 9: a time after the kind, online from 8") {
        auto summary = wagame::summarize(hex("f4 01 00 00 01 24 e2 47 5a"), 7);
        REQUIRE(summary.has_value());
        CHECK(summary.value().times == std::vector<wagame::TimeRecord>{{RECORDED_AT, TimestampKind::CREATION}});
        CHECK(summary.value().size == 9);
        CHECK(stream_in(7, summary.value()).mode == commands::REPLAY_FILE_MODE);
        summary = wagame::summarize(hex("f4 01 00 00 02 24 e2 47 5a"), 9);
        REQUIRE(summary.has_value());
        CHECK(summary.value().kind == BodyKind::MISSION);
        CHECK(stream_in(9, summary.value()).mode == commands::ONLINE_REPLAY_MODE);
        CHECK(wagame::summarize(hex("f4 01 00 00 01"), 8).error() == HeaderError::TRUNCATED);
    }

    SECTION("formats 10 and 11: a frame counter, the header format and time records") {
        auto summary = wagame::summarize(hex("00 00 0a 00 24 e2 47 5a 00 f4 01 00 00 01"), 10);
        REQUIRE(summary.has_value());
        CHECK(summary.value().format_version == 10);
        CHECK(summary.value().recorded_online);
        CHECK(summary.value().size == 14);
        CHECK(stream_in(10, summary.value()).mode == commands::ONLINE_REPLAY_MODE);
        summary = wagame::summarize(hex("00 00 03 00 24 e2 47 5a 00 f4 01 00 00 01"), 11);
        REQUIRE(summary.has_value());
        CHECK(summary.value().format_version == 3);  // below the container format is allowed
    }

    SECTION("formats 12 to 17: the network peer count") {
        auto summary = wagame::summarize(hex("00 00 00 0c 00 24 e2 47 5a 00 f4 01 00 00 01"), 12);
        REQUIRE(summary.has_value());
        CHECK(summary.value().peers == 0);
        CHECK(summary.value().size == 15);
        CHECK(stream_in(12, summary.value()).mode == commands::ONLINE_REPLAY_MODE);
        summary = wagame::summarize(hex("00 00 02 11 00 24 e2 47 5a 00 f4 01 00 00 01"), 17);
        REQUIRE(summary.has_value());
        CHECK(summary.value().peers == 2);
        CHECK(stream_in(17, summary.value()).mode == commands::ROUTED_REPLAY_MODE);
    }

    SECTION("formats 18 to 20: the online byte") {
        const auto prefix = [](std::uint8_t online, std::uint16_t format) {
            Bytes header{0, 0, online, static_cast<std::uint8_t>(format), 0};
            const Bytes rest = hex("24 e2 47 5a 00 f4 01 00 00 03");
            header.insert(header.end(), rest.begin(), rest.end());
            return wagame::summarize(header, format);
        };
        auto summary = prefix(0, 20);
        REQUIRE(summary.has_value());
        CHECK_FALSE(summary.value().recorded_online);
        CHECK(stream_in(20, summary.value()).mode == commands::REPLAY_FILE_MODE);
        summary = prefix(1, 18);
        REQUIRE(summary.has_value());
        CHECK(summary.value().recorded_online);
        CHECK(summary.value().peers == 0);
        CHECK(stream_in(18, summary.value()).mode == commands::ONLINE_REPLAY_MODE);
        summary = prefix(2, 19);
        REQUIRE(summary.has_value());
        CHECK(summary.value().peers == 1);
        CHECK(summary.value().kind == BodyKind::MISSION_CONDITION_1_OR_3);
        CHECK(stream_in(19, summary.value()).mode == commands::ROUTED_REPLAY_MODE);
        summary = prefix(3, 20);
        REQUIRE(summary.has_value());
        CHECK(summary.value().peers == 2);
    }

    SECTION("three time records, newest first in the file") {
        const auto summary =
            wagame::summarize(hex("00 00 00 13 00 00 e3 47 5a 01 80 e2 47 5a 02 24 e2 47 5a 00 f4 01 00 00 01"), 19);
        REQUIRE(summary.has_value());
        CHECK(summary.value().times == std::vector<wagame::TimeRecord>{{0x5A47E300, TimestampKind::REDUB},
                                                                       {0x5A47E280, TimestampKind::UNDO},
                                                                       {RECORDED_AT, TimestampKind::CREATION}});
        CHECK(summary.value().size == 25);
    }

    SECTION("the extremes WA.exe accepts") {
        auto summary = wagame::summarize(hex("00 00 00 14 00 24 e2 47 5a 00 fc ff ff ff 01"), 20);
        REQUIRE(summary.has_value());
        CHECK(summary.value().logic_version == -4);
        summary = wagame::summarize(hex("00 00 00 01 00 24 e2 47 5a 00 f4 01 00 00 01"), 20);
        REQUIRE(summary.has_value());
        CHECK(summary.value().format_version == 1);
    }
}

TEST_CASE("a header prefix writes back as summarize read it", "[wagame]") {
    struct Prefix {
        std::uint16_t format;
        std::string_view bytes;
    };

    for (const auto& [format, bytes] : std::to_array<Prefix>({
             {6, "f4 01 00 00 01"},
             {7, "f4 01 00 00 01 24 e2 47 5a"},
             {9, "fc ff ff ff 03 24 e2 47 5a"},
             {10, "00 00 0a 00 24 e2 47 5a 00 f4 01 00 00 01"},
             {12, "00 00 00 0c 00 24 e2 47 5a 00 f4 01 00 00 01"},
             {17, "00 00 02 11 00 24 e2 47 5a 00 f4 01 00 00 02"},
             {18, "00 00 01 12 00 24 e2 47 5a 00 f4 01 00 00 01"},
             {19, "00 00 00 13 00 00 e3 47 5a 01 80 e2 47 5a 02 24 e2 47 5a 00 f4 01 00 00 01"},
             {20, "00 00 03 14 00 24 e2 47 5a 00 f4 01 00 00 03"},
         })) {
        const Bytes prefix = hex(bytes);
        const auto summary = wagame::summarize(prefix, format);
        REQUIRE(summary.has_value());
        const auto written = wagame::write_prefix(summary.value(), format);
        REQUIRE(written.has_value());
        CHECK(written.value() == prefix);
    }
}

TEST_CASE("a summary the container format cannot hold as it is is not written", "[wagame]") {
    const auto summary_of = [](std::string_view bytes, std::uint16_t format) {
        const auto summary = wagame::summarize(hex(bytes), format);
        REQUIRE(summary.has_value());
        return summary.value();
    };
    const auto error = [](const wagame::HeaderSummary& summary, std::uint16_t format) {
        const auto written = wagame::write_prefix(summary, format);
        REQUIRE_FALSE(written.has_value());
        return written.error();
    };
    const wagame::TimeRecord created{RECORDED_AT, TimestampKind::CREATION};
    const wagame::TimeRecord redub{RECORDED_AT, TimestampKind::REDUB};

    // Below container format 10 the header format is the container format.
    wagame::HeaderSummary summary = summary_of("f4 01 00 00 01", 6);
    summary.format_version = 5;
    CHECK(error(summary, 6) == HeaderWriteError::PREFIX_LAYOUT);
    // Below 18 the container format says whether a recording is online, and below 12 there are no peers.
    summary = summary_of("f4 01 00 00 01", 6);
    summary.recorded_online = true;
    CHECK(error(summary, 6) == HeaderWriteError::PREFIX_LAYOUT);
    summary = summary_of("f4 01 00 00 01 24 e2 47 5a", 9);
    summary.recorded_online = false;
    CHECK(error(summary, 9) == HeaderWriteError::PREFIX_LAYOUT);
    summary = summary_of("00 00 00 0c 00 24 e2 47 5a 00 f4 01 00 00 01", 12);
    summary.recorded_online = false;
    CHECK(error(summary, 12) == HeaderWriteError::PREFIX_LAYOUT);
    summary = summary_of("00 00 0a 00 24 e2 47 5a 00 f4 01 00 00 01", 10);
    summary.peers = 1;
    CHECK(error(summary, 10) == HeaderWriteError::PREFIX_LAYOUT);
    // From 18 the online byte holds 0 offline and peers + 1 online.
    summary = summary_of("00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 01", 20);
    summary.peers = 1;
    CHECK(error(summary, 20) == HeaderWriteError::PREFIX_LAYOUT);
    summary.recorded_online = true;
    summary.peers = 0xFF;
    CHECK(error(summary, 20) == HeaderWriteError::PREFIX_LAYOUT);
    // Time records: none below 7, one CREATION from 7 to 9, from 10 one CREATION at the end.
    summary = summary_of("f4 01 00 00 01", 6);
    summary.times = {created};
    CHECK(error(summary, 6) == HeaderWriteError::PREFIX_LAYOUT);
    summary = summary_of("f4 01 00 00 01 24 e2 47 5a", 7);
    summary.times.clear();
    CHECK(error(summary, 7) == HeaderWriteError::PREFIX_LAYOUT);
    summary.times = {redub};
    CHECK(error(summary, 7) == HeaderWriteError::PREFIX_LAYOUT);
    summary.times = {created, created};
    CHECK(error(summary, 7) == HeaderWriteError::PREFIX_LAYOUT);
    summary = summary_of("00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 01", 20);
    summary.times.clear();
    CHECK(error(summary, 20) == HeaderWriteError::PREFIX_LAYOUT);
    summary.times = {redub};
    CHECK(error(summary, 20) == HeaderWriteError::PREFIX_LAYOUT);
    summary.times = {created, redub};
    CHECK(error(summary, 20) == HeaderWriteError::PREFIX_LAYOUT);
    // The size it says it has.
    summary = summary_of("00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 01", 20);
    summary.size = 14;
    CHECK(error(summary, 20) == HeaderWriteError::PREFIX_SIZE);
}

TEST_CASE("a prefix WA.exe refuses is written as it is", "[wagame]") {
    const auto rewritten_error = [](const wagame::HeaderSummary& summary, std::uint16_t format) {
        const auto written = wagame::write_prefix(summary, format);
        REQUIRE(written.has_value());
        return wagame::summarize(written.value(), format).error();
    };
    auto summary = wagame::summarize(hex("00 00 00 0c 00 24 e2 47 5a 00 f4 01 00 00 01"), 12);
    REQUIRE(summary.has_value());
    summary->peers = 5;
    CHECK(rewritten_error(*summary, 12) == HeaderError::PEER_COUNT_OUT_OF_RANGE);
    summary = wagame::summarize(hex("00 00 01 14 00 24 e2 47 5a 00 f4 01 00 00 01"), 20);
    REQUIRE(summary.has_value());
    summary->peers = 3;
    CHECK(rewritten_error(*summary, 20) == HeaderError::PEER_COUNT_OUT_OF_RANGE);
    summary->peers = 0;
    summary->logic_version = 501;
    CHECK(rewritten_error(*summary, 20) == HeaderError::LOGIC_VERSION_OUT_OF_RANGE);
}

TEST_CASE("container formats other than 2 to 20 have no prefix to read", "[wagame]") {
    const Bytes header = hex("00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 01");
    CHECK(wagame::summarize(header, 0).error() == HeaderError::CONTAINER_FORMAT_OUT_OF_RANGE);
    CHECK(wagame::summarize(header, 1).error() == HeaderError::CONTAINER_FORMAT_UNSUPPORTED);
    CHECK(wagame::summarize(header, 21).error() == HeaderError::CONTAINER_FORMAT_OUT_OF_RANGE);
    // WORMHEAD's own chunk is half of what its match is: the file is read whole.
    CHECK(wagame::summarize(header, wagame::WORMHEAD_FORMAT).error() == HeaderError::CONTAINER_FORMAT_OUT_OF_RANGE);
    CHECK(wagame::summarize(hex("f4 01 00 00 01"), 2).has_value());
}

TEST_CASE("the decoder gets the container format, not the header format", "[wagame]") {
    const auto summary = wagame::summarize(hex("00 00 00 0c 00 24 e2 47 5a 00 f4 01 00 00 01"), 20);
    REQUIRE(summary.has_value());
    CHECK(summary.value().format_version == 12);
    const auto stream = stream_in(20, summary.value());
    CHECK(stream.format_version == 20);
    CHECK(stream.protocol_version == 500);
}

TEST_CASE("header prefixes WA.exe refuses", "[wagame]") {
    const auto error = [](std::string_view header, std::uint16_t format) {
        return wagame::summarize(hex(header), format).error();
    };
    CHECK(error("00", 10) == HeaderError::TRUNCATED);
    CHECK(error("01 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 01", 20) == HeaderError::FRAME_COUNTER_NOT_ZERO);
    CHECK(error("00 01 00 14 00 24 e2 47 5a 00 f4 01 00 00 01", 20) == HeaderError::FRAME_COUNTER_NOT_ZERO);
    CHECK(error("00 00", 12) == HeaderError::TRUNCATED);
    CHECK(error("00 00 03 0c 00 24 e2 47 5a 00 f4 01 00 00 01", 12) == HeaderError::PEER_COUNT_OUT_OF_RANGE);
    CHECK(error("00 00 ff 0c 00 24 e2 47 5a 00 f4 01 00 00 01", 12) == HeaderError::PEER_COUNT_OUT_OF_RANGE);
    CHECK(error("00 00", 20) == HeaderError::TRUNCATED);
    CHECK(error("00 00 04 14 00 24 e2 47 5a 00 f4 01 00 00 01", 20) == HeaderError::PEER_COUNT_OUT_OF_RANGE);
    CHECK(error("00 00 80 14 00 24 e2 47 5a 00 f4 01 00 00 01", 20) == HeaderError::PEER_COUNT_OUT_OF_RANGE);
    CHECK(error("00 00 00 14", 20) == HeaderError::TRUNCATED);
    CHECK(error("00 00 00 00 00 24 e2 47 5a 00 f4 01 00 00 01", 20) == HeaderError::FORMAT_OUT_OF_RANGE);
    CHECK(error("00 00 00 0d 00 24 e2 47 5a 00 f4 01 00 00 01", 12) == HeaderError::FORMAT_OUT_OF_RANGE);
    CHECK(error("00 00 00 14 01 24 e2 47 5a 00 f4 01 00 00 01", 20) == HeaderError::FORMAT_OUT_OF_RANGE);
    CHECK(error("00 00 00 14 00 24 e2 47", 20) == HeaderError::TRUNCATED);
    CHECK(error("00 00 00 14 00 24 e2 47 5a", 20) == HeaderError::TRUNCATED);
    CHECK(error("00 00 00 14 00 24 e2 47 5a 03 f4 01 00 00 01", 20) == HeaderError::TIMESTAMP_KIND_OUT_OF_RANGE);
    // A REDUB record makes the logic version and the kind the next time and kind.
    CHECK(error("00 00 00 14 00 24 e2 47 5a 01 f4 01 00 00 01", 20) == HeaderError::TRUNCATED);
    CHECK(error("00 00 00 14 00 24 e2 47 5a 00 f4 01", 20) == HeaderError::TRUNCATED);
    CHECK(error("00 00 00 14 00 24 e2 47 5a 00 fb ff ff ff 01", 20) == HeaderError::LOGIC_VERSION_OUT_OF_RANGE);
    CHECK(error("00 00 00 14 00 24 e2 47 5a 00 f5 01 00 00 01", 20) == HeaderError::LOGIC_VERSION_OUT_OF_RANGE);
    CHECK(error("00 00 00 14 00 24 e2 47 5a 00 00 00 00 80 01", 20) == HeaderError::LOGIC_VERSION_OUT_OF_RANGE);
    CHECK(error("00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00", 20) == HeaderError::TRUNCATED);
    CHECK(error("00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 00", 20) == HeaderError::BODY_KIND_OUT_OF_RANGE);
    CHECK(error("00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 04", 20) == HeaderError::BODY_KIND_OUT_OF_RANGE);
    CHECK(error("00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 ff", 20) == HeaderError::BODY_KIND_OUT_OF_RANGE);
    CHECK(error("f5 01 00 00 01", 6) == HeaderError::LOGIC_VERSION_OUT_OF_RANGE);
}

TEST_CASE("broken containers", "[wagame]") {
    const Bytes rest =
        hex("08 00 00 00 ff ff ff ff 00 00 00 00 0f 00 00 00 00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 01");
    const auto with_magic = [&rest](std::string_view start) {
        Bytes bytes = hex(start);
        bytes.insert(bytes.end(), rest.begin(), rest.end());
        return wagame::parse(bytes);
    };
    CHECK(wagame::parse(Bytes{}).error() == ParseError::BAD_MAGIC);
    CHECK(wagame::parse(hex("57 41 14")).error() == ParseError::BAD_MAGIC);
    CHECK(with_magic("57 42 14 00").error() == ParseError::BAD_MAGIC);
    CHECK(with_magic("77 61 14 00").error() == ParseError::BAD_MAGIC);
    CHECK(with_magic("41 57 14 00").error() == ParseError::BAD_MAGIC);
    CHECK(with_magic("57 41 00 00").error() == ParseError::BAD_FORMAT);
    CHECK(with_magic("57 41 15 00").error() == ParseError::BAD_FORMAT);
    CHECK(with_magic("57 41 56 48").error() == ParseError::BAD_FORMAT);  // beside WORMHEAD's own
    CHECK(with_magic("57 41 58 48").error() == ParseError::BAD_FORMAT);
    CHECK(with_magic("57 41 14 01").error() == ParseError::BAD_FORMAT);  // the format is a u16
    CHECK(with_magic("57 41 ff ff").error() == ParseError::BAD_FORMAT);
    CHECK(with_magic("57 41 01 00").error() == ParseError::UNSUPPORTED_FORMAT);
    CHECK(with_magic("57 41 14 00").has_value());
    CHECK(wagame::parse(hex("57 41 14 00 08 00")).error() == ParseError::TRUNCATED_DESCRIPTOR);
    CHECK(wagame::parse(hex("57 41 14 00 09 00 00 00 ff ff ff ff 00 00 00 00")).error() ==
          ParseError::TRUNCATED_DESCRIPTOR);
    CHECK(wagame::parse(hex("57 41 01 00 09 00 00 00 ff ff ff ff 00 00 00 00")).error() ==
          ParseError::TRUNCATED_DESCRIPTOR);
    CHECK(wagame::parse(hex("57 41 14 00 00 00 00 00 0f 00 00 00")).error() == ParseError::EMPTY_DESCRIPTOR);
    CHECK(wagame::parse(hex("57 41 14 00 08 00 00 00 ff ff ff ff 00 00 00 00")).error() ==
          ParseError::TRUNCATED_HEADER);
    CHECK(wagame::parse(hex("57 41 14 00 08 00 00 00 ff ff ff ff 00 00 00 00 10 00 00 00 00")).error() ==
          ParseError::TRUNCATED_HEADER);
    CHECK(wagame::parse(hex("57 41 14 00 08 00 00 00 ff ff ff ff 00 00 00 00 00 00 00 00")).error() ==
          ParseError::EMPTY_HEADER);
}

TEST_CASE("a minimal file of each container format family writes back", "[wagame]") {
    struct Minimal {
        std::uint16_t format;
        std::string_view header;
    };

    for (const auto& [format, header] : std::to_array<Minimal>({
             {6, "f4 01 00 00 01"},
             {9, "f4 01 00 00 02 24 e2 47 5a"},
             {12, "00 00 00 0c 00 24 e2 47 5a 00 f4 01 00 00 01"},
             {20, "00 00 00 14 00 24 e2 47 5a 00 f4 01 00 00 01"},
         })) {
        const Bytes bytes = [&] {
            Bytes body = file_with(format, hex(header));
            body.insert(body.end(), {30, 7, 2});
            return body;
        }();
        const auto file = wagame::parse(bytes);
        REQUIRE(file.has_value());
        CHECK(file.value().container_format == format);
        CHECK(file.value().body == Bytes{30, 7, 2});
        CHECK(wagame::write(file.value()) == bytes);
        CHECK(wagame::summarize(file.value().header, format).has_value());
    }
}

TEST_CASE("a file of WORMHEAD's own says what its match was played by", "[wagame]") {
    const Bytes bytes =
        own_file(OFFLINE_PREFIX, "12 00 00 00 02 00 01 00 01 03 00 00 00 0a 0b 0c ee ef 00 00 11 22 f0 03 02");
    CHECK(bytes[0] == 'W');
    CHECK(bytes[1] == 'A');
    CHECK(bytes[2] == 'W');
    CHECK(bytes[3] == 'H');
    const auto file = wagame::parse(bytes);
    REQUIRE(file.has_value());
    CHECK(file.value().container_format == wagame::WORMHEAD_FORMAT);
    CHECK(file.value().header == hex(OFFLINE_PREFIX));
    CHECK(file.value().wormhead == wagame::WormheadPart{.logic_version = 0x10002,
                                                        .online = true,
                                                        .rules = hex("0a 0b 0c"),
                                                        .trailing = hex("ee ef 00 00 11 22")});
    CHECK(file.value().body == hex("f0 03 02"));
    CHECK(wagame::write(file.value()) == bytes);

    // Its header is one of format 20, and its stream carries WORMHEAD's
    // commands.
    const auto summary = wagame::summarize(file.value());
    REQUIRE(summary.has_value());
    CHECK(summary == wagame::summarize(hex(OFFLINE_PREFIX), wagame::NEWEST_FORMAT));
    const auto stream = wagame::replay_stream(file.value(), summary.value());
    CHECK(stream.format_version == wagame::NEWEST_FORMAT);
    CHECK(stream.wormhead_commands);
    const auto body = wagame::decode_body(file.value().body, stream);
    REQUIRE(body.has_value());
    REQUIRE(body.value().size() == 2);
    CHECK(body.value()[0].command.id == commands::Id::OPEN_ROUND);
    CHECK(wagame::encode_body(body.value(), stream).value() == file.value().body);

    // A match on one computer, by a version that adds nothing.
    const Bytes offline = own_file(OFFLINE_PREFIX, "0a 00 00 00 00 00 01 00 00 01 00 00 00 0a 02");
    const auto on_one_computer = wagame::parse(offline);
    REQUIRE(on_one_computer.has_value());
    CHECK(on_one_computer.value().wormhead ==
          wagame::WormheadPart{.logic_version = 0x10000, .online = false, .rules = hex("0a")});
    CHECK(wagame::write(on_one_computer.value()) == offline);

    // A file of WA.exe's has no such part.
    wagame::File original = file.value();
    original.container_format = wagame::NEWEST_FORMAT;
    original.wormhead.reset();
    Bytes expected = file_with(wagame::NEWEST_FORMAT, hex(OFFLINE_PREFIX));
    expected.insert(expected.end(), original.body.begin(), original.body.end());
    CHECK(wagame::write(original) == expected);
    CHECK_FALSE(wagame::replay_stream(original, summary.value()).wormhead_commands);
}

TEST_CASE("a damaged part of WORMHEAD's own is refused", "[wagame]") {
    for (const std::string_view tail : {
             "",                                              // the part is missing
             "0a 00 00",                                      // its size is cut off
             "0a 00 00 00 00 00 01 00 01 01 00 00 00",        // it runs past the file
             "00 00 00 00 02",                                // it is empty
             "08 00 00 00 00 00 01 00 01 01 00 00",           // it ends inside a field
             "09 00 00 00 00 00 01 00 01 00 00 00 00",        // no rules
             "0a 00 00 00 00 00 01 00 01 02 00 00 00 0a",     // the rules run past it
             "0a 00 00 00 00 00 01 00 02 01 00 00 00 0a 02",  // neither online nor offline
         }) {
        CAPTURE(tail);
        CHECK(wagame::parse(own_file(OFFLINE_PREFIX, tail)).error() == ParseError::DAMAGED_WORMHEAD_FILE);
    }
}

TEST_CASE("a file of WORMHEAD's own that is cut off anywhere before its commands is damaged", "[wagame]") {
    const Bytes whole = own_file(OFFLINE_PREFIX, "0a 00 00 00 00 00 01 00 01 01 00 00 00 0a");
    REQUIRE(wagame::parse(whole).has_value());
    constexpr std::size_t FORMAT_END = 4;
    for (std::size_t size = FORMAT_END; size < whole.size(); ++size) {
        CAPTURE(size);
        CHECK(wagame::parse(std::span(whole).first(size)).error() == ParseError::DAMAGED_WORMHEAD_FILE);
    }

    CHECK(wagame::parse(std::span(whole).first(FORMAT_END - 1)).error() == ParseError::BAD_MAGIC);
}

TEST_CASE("a file of WORMHEAD's own is never one of the original game's online recordings", "[wagame]") {
    constexpr std::string_view PART = "0a 00 00 00 00 00 01 00 01 01 00 00 00 0a";
    for (const std::string_view prefix :
         {"00 00 01 14 00 24 e2 47 5a 00 f4 01 00 00 01", "00 00 02 14 00 24 e2 47 5a 00 f4 01 00 00 01"}) {
        CAPTURE(prefix);
        CHECK(wagame::summarize(hex(prefix), wagame::NEWEST_FORMAT).has_value());
        const auto file = wagame::parse(own_file(prefix, PART));
        REQUIRE(file.has_value());
        CHECK(wagame::summarize(file.value()).error() == HeaderError::PEER_COUNT_OUT_OF_RANGE);
    }

    const auto cut = wagame::parse(own_file("00 00 00", PART));
    REQUIRE(cut.has_value());
    CHECK(wagame::summarize(cut.value()).error() == HeaderError::TRUNCATED);
}

TEST_CASE("WA.exe's return values for each failure", "[wagame]") {
    CHECK(wagame::original_result(ParseError::BAD_MAGIC) == -2);
    CHECK(wagame::original_result(ParseError::BAD_FORMAT) == -3);
    CHECK(wagame::original_result(ParseError::TRUNCATED_DESCRIPTOR) == -2);
    CHECK(wagame::original_result(ParseError::EMPTY_DESCRIPTOR) == -1);
    CHECK(wagame::original_result(ParseError::UNSUPPORTED_FORMAT) == -9);
    CHECK(wagame::original_result(ParseError::TRUNCATED_HEADER) == -2);
    CHECK(wagame::original_result(ParseError::EMPTY_HEADER) == -1);
    CHECK(wagame::original_result(ParseError::DAMAGED_WORMHEAD_FILE) == -3);
    CHECK(wagame::original_result(HeaderError::TRUNCATED) == -2);
    CHECK(wagame::original_result(HeaderError::FRAME_COUNTER_NOT_ZERO) == -3);
    CHECK(wagame::original_result(HeaderError::PEER_COUNT_OUT_OF_RANGE) == -2);
    CHECK(wagame::original_result(HeaderError::FORMAT_OUT_OF_RANGE) == -2);
    CHECK(wagame::original_result(HeaderError::TIMESTAMP_KIND_OUT_OF_RANGE) == -2);
    CHECK(wagame::original_result(HeaderError::LOGIC_VERSION_OUT_OF_RANGE) == -3);
    CHECK(wagame::original_result(HeaderError::BODY_KIND_OUT_OF_RANGE) == -2);
}

TEST_CASE("command stream errors and skipped commands", "[wagame]") {
    const commands::Stream replay{.mode = commands::REPLAY_FILE_MODE, .protocol_version = 500, .format_version = 20};
    auto body = wagame::decode_body(Bytes{2, 1}, replay);
    CHECK(body.error().error == commands::DecodeError::NOT_A_COMMAND);
    CHECK(body.error().offset == 1);
    body = wagame::decode_body(Bytes{2, 8, 1, 2}, replay);
    CHECK(body.error().error == commands::DecodeError::NEED_MORE_BYTES);
    CHECK(body.error().offset == 1);

    // Command 10 decodes from a routed stream but is not written to mode -1.
    const auto routed = wagame::decode_body(
        Bytes{10, 4, 2}, commands::Stream{.mode = commands::ROUTED_REPLAY_MODE, .format_version = 20});
    REQUIRE(routed.has_value());
    CHECK(routed.value().size() == 2);
    CHECK(wagame::encode_body(routed.value(), replay).value() == Bytes{2});

    // A carried command encode refuses fails the body: a chat whose text has
    // no terminator, after a frame end.
    commands::Command unterminated;
    unterminated.id = commands::Id::CHAT;
    std::ranges::fill(unterminated.payload.bytes().subspan(0x0C), std::uint8_t{'y'});
    const std::array<wagame::RecordedCommand, 3> refused{
        {{0, routed.value().back().command}, {1, unterminated}, {2, unterminated}}};
    const auto encoded = wagame::encode_body(refused, replay);
    REQUIRE_FALSE(encoded.has_value());
    CHECK(encoded.error().error == commands::EncodeError::INVALID_PAYLOAD);
    CHECK(encoded.error().index == 1);
}

TEST_CASE("an online recording without its peers' streams has the engine run the frames between turns", "[wagame]") {
    wagame::HeaderSummary summary{};
    CHECK_FALSE(wagame::engine_runs_frames(12, summary));
    summary.recorded_online = true;
    CHECK(wagame::engine_runs_frames(10, summary));
    CHECK(wagame::engine_runs_frames(19, summary));
    summary.peers = 2;
    CHECK(wagame::engine_runs_frames(12, summary));
    CHECK_FALSE(wagame::engine_runs_frames(13, summary));
    summary.recorded_online = false;
    CHECK_FALSE(wagame::engine_runs_frames(12, summary));
}
