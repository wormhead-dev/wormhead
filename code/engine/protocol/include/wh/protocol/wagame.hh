// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::wagame -- the .WAgame replay file of WA.exe 3.8.1.
//
// A file is "WA" and a u16 container format, the map descriptor (u32 size and
// the bytes), the header chunk (u32 size and the bytes) and the recorded
// command stream to the end of the file. WA.exe writes the first three when a
// match starts and appends one engine frame of commands at a time. 3.8.1
// writes container format 20 and reads 1 to 20; the community's replays use
// 12, 19 and 20.
//
// A match played by WORMHEAD rules is no match of WA.exe's, so its recording
// has a container format of WORMHEAD's own, which WA.exe refuses to open. It
// is a file of format 20 with one block more, WORMHEAD's part (WormheadPart),
// between the header chunk and the command stream, and its stream can hold the
// commands of WORMHEAD's rounds (docs/formats/protocol/wormhead_replay.md).
//
// The header chunk starts with a prefix whose shape depends on the container
// format (see summarize) and continues with the match or mission setup and
// the team slots, which wagame_header.hh reads. The command stream decodes
// with wh::protocol::commands in the stream replay_stream gives.
//
// Everything works on spans, so no file I/O is needed.
#pragma once

#include <wh/protocol/commands.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace wh::protocol::wagame {

inline constexpr std::uint16_t MAGIC = 0x4157;          // the bytes "WA"
inline constexpr std::uint16_t NEWEST_FORMAT = 20;      // what 3.8.1 writes
inline constexpr std::uint16_t STRUCT_DUMP_FORMAT = 1;  // read, not supported (see ParseError)
// WORMHEAD's own, the bytes "WH": far from the numbers the original game counts
// up to. It never changes; WormheadPart says which version made the file.
inline constexpr std::uint16_t WORMHEAD_FORMAT = 0x4857;

// What a file of WORMHEAD's own says of its match and WA.exe's formats have no
// place for: a u32 size, then the fields in this order. A later version may
// only add to its end.
struct WormheadPart {
    // The logic version of WORMHEAD's own the match was played at (s32).
    std::int32_t logic_version = 0;
    // The match was played over a network (u8, 0 or 1).
    bool online = false;
    // The match's rules block (u32 size, not 0, and the bytes;
    // wh/assets/game_files/wormhead_rules.hh).
    std::vector<std::uint8_t> rules{};
    // What a later version added.
    std::vector<std::uint8_t> trailing{};

    friend bool operator==(const WormheadPart&, const WormheadPart&) = default;
};

struct File {
    std::uint16_t container_format = NEWEST_FORMAT;
    std::vector<std::uint8_t> map_descriptor;
    std::vector<std::uint8_t> header;  // the header chunk
    std::optional<WormheadPart> wormhead{};  // in a file of WORMHEAD_FORMAT, and only there
    std::vector<std::uint8_t> body;  // the recorded command stream

    friend bool operator==(const File&, const File&) = default;
};

enum class ParseError : std::uint8_t {
    BAD_MAGIC,             // not "WA", or shorter than 4 bytes (WA.exe: -2)
    BAD_FORMAT,            // a container format outside 1..20 that isn't WORMHEAD's own (-3)
    TRUNCATED_DESCRIPTOR,  // the map descriptor runs past the file (-2)
    EMPTY_DESCRIPTOR,      // a map descriptor of size 0, which WA.exe cannot read (-1)
    UNSUPPORTED_FORMAT,    // format 1: an old build's own header layout; no known replay uses it
    TRUNCATED_HEADER,      // the header chunk runs past the file (-2)
    EMPTY_HEADER,          // a header chunk of size 0 (-1)
    // A file of WORMHEAD's own whose map descriptor or header chunk is cut off or
    // empty, or whose part runs past the file, ends inside a field, has no rules
    // or a network mark other than 0 and 1 (-3, as for every file of its format).
    DAMAGED_WORMHEAD_FILE,
};

[[nodiscard]] std::expected<File, ParseError> parse(std::span<const std::uint8_t> bytes);

// The bytes of `file`, laid out as the game writes them, with WORMHEAD's part
// where the file has one.
[[nodiscard]] std::vector<std::uint8_t> write(const File& file);

// The container format whose header chunk and commands a file of
// `container_format` has: the same, and for WORMHEAD's own WA.exe's newest.
[[nodiscard]] constexpr std::uint16_t chunk_format(std::uint16_t container_format) {
    return container_format == WORMHEAD_FORMAT ? NEWEST_FORMAT : container_format;
}

// What a time record says happened to the recording (the /getlog writer
// prints the language text LOG_TS_CREATION + kind).
enum class TimestampKind : std::uint8_t {
    CREATION = 0,  // ends the list: the original recording time
    REDUB = 1,
    UNDO = 2,
};

struct TimeRecord {
    std::uint32_t time = 0;  // time_t, low 32 bits
    TimestampKind kind = TimestampKind::CREATION;

    friend bool operator==(const TimeRecord&, const TimeRecord&) = default;
};

// The byte that ends the prefix: what the rest of the header chunk sets up
// (WA.exe refuses any other value).
enum class BodyKind : std::uint8_t {
    MATCH = 1,  // a match set up in the front end
    // A mission. WA.exe writes 3 when the mission's WinningCondition is 1 or
    // 3, and 2 otherwise.
    MISSION = 2,
    MISSION_CONDITION_1_OR_3 = 3,
};

// The header chunk's prefix, up to the body kind. By container format:
//   10 and up: u16 frame counter, always 0
//   12 to 17:  u8 network peer count, 0 to 2
//   18 and up: u8 v, 0 to 3: v != 0 marks an online recording, v - 1 peers when v is 2 or 3
//   10 and up: u16 header format, 1 to the container format and at most 20
//   10 and up: time records (u32 time, u8 kind) up to and including the first CREATION
//   all:       s32 logic version, -4 to 500; u8 body kind, 1 to 3
//   7 to 9:    one u32 time after the body kind, a CREATION record
// Below 10 the header format is the container format; from 8 to 17 a
// recording counts as online.
struct HeaderSummary {
    bool recorded_online = false;
    // Network peers (routed mode -2 when not 0). Only container formats from 12
    // on carry it: below 12 WA.exe keeps the peer count the previous load or
    // match left and checks the players against it; 0 is what a fresh process
    // has.
    std::uint8_t peers = 0;
    std::uint16_t format_version = 0;      // the header format: decides the layout after the prefix
    std::vector<TimeRecord> times;         // in file order; the last is the CREATION record
    std::int32_t logic_version = 0;
    BodyKind kind{};                       // 0 until a prefix is read
    std::size_t size = 0;                  // the prefix's bytes: where the rest of the header starts

    friend bool operator==(const HeaderSummary&, const HeaderSummary&) = default;
};

// Why WA.exe refuses a header chunk: the prefix's errors (summarize) and those
// of the rest of the chunk (parse_header in wagame_header.hh), with the value
// WA.exe throws (original_result, checked against WA.exe's).
enum class HeaderError : std::uint8_t {
    TRUNCATED,                          // a field runs past the header chunk (WA.exe: -2)
    FRAME_COUNTER_NOT_ZERO,             // (-3)
    PEER_COUNT_OUT_OF_RANGE,            // (-2)
    FORMAT_OUT_OF_RANGE,                // the header format is 0, above the container format or above 20 (-2)
    TIMESTAMP_KIND_OUT_OF_RANGE,        // (-2)
    LOGIC_VERSION_OUT_OF_RANGE,         // (-3)
    BODY_KIND_OUT_OF_RANGE,             // (-2)
    BAD_SCHEME_MAGIC,                   // the scheme does not start "SCHM" (-2)
    UNKNOWN_SCHEME_VERSION,             // a scheme version other than 1, 2 or 3 (-3)
    SCHEME_LENGTH_MISMATCH,             // header format 20: a version 1 length not 221, version 2 not 297 (-2)
    EXTENDED_SCHEME_BEFORE_FORMAT_20,   // a version 3 scheme below header format 20 (-3)
    EXTENDED_SCHEME_TOO_SHORT,          // a version 3 length of 0x129 or less (-2)
    EXTENDED_SCHEME_TOO_LONG,           // a version 3 length above 0x197 (-3)
    EXTENDED_OPTIONS_INVALID,           // WA.exe's check of the extended options refuses them (-2)
    STRING_TOO_LONG,                    // a counted string longer than its field (-2)
    TOO_FEW_PLAYERS_FOR_PEERS,          // network peers but fewer than 2 players (-2)
    FIRST_PLAYER_SLOT_EMPTY,            // players, but none in slot 0 (-2)
    LOCAL_SLOT_NOT_PRESENT,             // the local slot holds no player, or is not 0 without players (-2)
    TEAM_PLAYER_OUT_OF_RANGE,           // a team's player outside -100..12 (-2)
    TEAM_ALLIANCE_OUT_OF_RANGE,         // a team's alliance outside 0..5 (-2)
    WORM_COUNT_OUT_OF_RANGE,            // a team's worm count outside 1..8 (-2)
    NO_TEAMS,                           // no team slot is used (-2)
    LEAD_ALLIANCE_OUT_OF_RANGE,         // the lead alliance is not one of the alliances in use (-2)
    FIRST_TEAM_OUT_OF_RANGE,            // an alliance's first team is not one of the teams (-2)
    WORM_SELECT_OUT_OF_RANGE,           // the worm-select byte is not 0 or 1 (-2)
    MISSION_NAME_COUNT_OUT_OF_RANGE,    // a mission names more than 13 players (-2)
    MISSION_FIXED_WEAPON_OUT_OF_RANGE,  // a mission worm's fixed weapon above 70, the last weapon kind (-2)
    MISSION_EVENT_COUNT_OUT_OF_RANGE,  // a mission's event queue or sequence longer than 128 (-2)
    // Container formats this reader never sees: 0, 21 up and 1. WA.exe refuses
    // 0 and 21 up before it reads the header (-3), and reads format 1's header
    // in an old build's own layout, not with this code (-9 in /getscheme's
    // mode, as ParseError::UNSUPPORTED_FORMAT).
    CONTAINER_FORMAT_OUT_OF_RANGE,
    CONTAINER_FORMAT_UNSUPPORTED,
};

// What write_prefix and write_header refuse: a header no chunk holds as it
// is, because the reader would read the bytes written for it as another
// header. A value WA.exe only refuses (a worm count of 9, a string longer
// than its field) is written, and parse_header names WA.exe's error.
enum class HeaderWriteError : std::uint8_t {
    // The prefix's fields against the container format: the header format
    // below 10, where the container format is the header format; the online
    // flag below 18, where formats 8 and up are online; peers below 12,
    // offline peers or 255 online peers from 18; and the time records: none
    // below 7, one CREATION from 7 to 9, and from 10 a list whose only
    // CREATION is its last record.
    PREFIX_LAYOUT,
    PREFIX_SIZE,  // HeaderSummary::size is not the size of the prefix written
    SETUP_KIND,  // a MatchSetup for body kind 2 or 3, or a MissionSetup for kind 1
    FIELD_LAYOUT,  // an optional field holds a value the layout does not read, or none where it reads one
    WORMHEAD_PART,  // WORMHEAD's part has no rules, or its chunk is not an offline one of format 20
    NAME_FORM,  // a team or worm name not 17 raw bytes below logic version 10, or not counted from 10
    SCHEME_SIZE,  // below header format 20, a version 1 or 2 scheme of other than 0xD8 or 0x124 bytes
    EMPTY_MARKER,  // a present player or team slot whose marker is 0, which reads as an empty slot
    ALLIANCE_COUNT,  // not one alliance entry per alliance the present teams use
    EVENT_PAYLOAD,  // a mission event's payload is not the one its code reads
    LENGTH_OVERFLOW,  // a string over 255 bytes, more than 255 mission names or 65,535 entries in a queue
};

// The prefix of a header chunk of container format 2 to 20, or the first error
// WA.exe throws on it. Other container formats are refused
// (CONTAINER_FORMAT_OUT_OF_RANGE, _UNSUPPORTED), WORMHEAD's own too: its chunk
// says only half of what its match is.
[[nodiscard]] std::expected<HeaderSummary, HeaderError> summarize(std::span<const std::uint8_t> header,
                                                                  std::uint16_t container_format);

// The prefix of `file`'s header chunk. In a file of WORMHEAD's own it is one of
// format 20 without the online mark, which would have the original game's rules
// for an online recording play it; a chunk with it gives
// PEER_COUNT_OUT_OF_RANGE.
[[nodiscard]] std::expected<HeaderSummary, HeaderError> summarize(const File& file);

// The prefix bytes summarize read: write_prefix(*summarize(h, f), f) is the
// first summary.size bytes of h. Written as WA.exe writes them: the frame
// counter 0, the peer count (12 to 17) or the online byte (18 and up: 0
// offline, peers + 1 online), the time records in order, and for formats 7 to
// 9 each record's time after the kind. A summary the container format cannot
// hold as it is gives PREFIX_LAYOUT or PREFIX_SIZE.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, HeaderWriteError> write_prefix(const HeaderSummary& summary,
                                                                                      std::uint16_t container_format);

// The stream WA.exe decodes a file's command stream in, `summary` being its
// prefix: mode -2 with network peers, -3 for an online recording, -1 otherwise;
// the logic version; and the container format, which is what the decoder gets,
// not the header format. The stream of WORMHEAD's own file is one of format 20
// that carries WORMHEAD's commands too.
[[nodiscard]] commands::Stream replay_stream(const File& file, const HeaderSummary& summary);

// Whether WA.exe runs the frames between turns itself when it plays the file:
// a recording made online, unless its peers' streams are routed in it
// (container format 13 and later with peers). Such a file holds only the
// turns' frames.
[[nodiscard]] bool engine_runs_frames(std::uint16_t container_format, const HeaderSummary& summary);

struct RecordedCommand {
    std::size_t offset = 0;  // where the command starts in the body
    commands::Command command;
};

struct BodyError {
    commands::DecodeError error;
    std::size_t offset;  // where the failing command starts
};

// Decodes the whole command stream; every byte must belong to a command.
[[nodiscard]] std::expected<std::vector<RecordedCommand>, BodyError> decode_body(std::span<const std::uint8_t> body,
                                                                                 const commands::Stream& stream);

struct BodyEncodeError {
    commands::EncodeError error;
    std::size_t index;  // the refused command's place in the list
};

// Encodes the commands again; commands the stream does not carry are left
// out, as WA.exe leaves them out. A command the stream carries that
// commands::encode refuses (an invalid payload) fails the whole body.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, BodyEncodeError> encode_body(
    std::span<const RecordedCommand> recorded, const commands::Stream& stream);

// WA.exe's own return values, for comparisons with the original.
[[nodiscard]] std::int32_t original_result(ParseError error);
[[nodiscard]] std::int32_t original_result(HeaderError error);

}  // namespace wh::protocol::wagame
