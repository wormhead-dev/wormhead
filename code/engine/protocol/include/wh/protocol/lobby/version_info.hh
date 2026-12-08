// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby -- the version blob every player of a WA.exe 3.8.1
// network lobby carries: 49 bytes in the player info a joining client sends
// (lobby opcode 5) and in each row of the host's player table.
//
// The blob is a C string: the magic 0x697EE15E, then from byte 5 records of
// `length, tag, value`, and every zero byte from byte 4 on replaced by the
// distance to the next zero byte, so that no zero ends it early (a chain;
// the last link points at the terminator).
//
//   tag 0  2 bytes  1148 (what it counts is not decoded)
//   tag 2  1 byte   the language's index in WA.exe's list
//   tag 1  2 bytes  the country's two letters, when the player set them
//   tag 3  4 bytes  the highest logic version, 500
//   tag 4  4 bytes  an address, ^ 0xD25899A7 (the host writes the peer's)
//   tag 5  4 bytes  the build: (edition + 3 * (TimeDateStamp / 3)) ^ 0x15E3986B
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

namespace wh::protocol::lobby {

inline constexpr std::size_t VERSION_BLOB_SIZE = 49;
using VersionBlob = std::array<std::uint8_t, VERSION_BLOB_SIZE>;

inline constexpr std::uint32_t VERSION_BLOB_MAGIC = 0x697EE15E;
// The short form of older builds: this magic and one byte (tag 0's value).
inline constexpr std::uint32_t LEGACY_VERSION_BLOB_MAGIC = 0x4096F86B;

// 3.8.1's logic version, the most it plays.
inline constexpr std::int32_t LOGIC_VERSION = 500;
// WA.exe 3.8.1's PE TimeDateStamp, read from its header.
inline constexpr std::uint32_t BUILD_TIME_STAMP = 0x5FA8504C;

// The edition byte: the CD's build, or Steam's.
enum class Edition : std::uint8_t {
    CD = 0,
    STEAM = 1,
};

// What a client puts in its blob.
struct VersionInfo {
    // The language's index, or nothing when no record is written; WA.exe
    // starts at 0 and the Options page sets it.
    std::optional<std::uint8_t> language = std::uint8_t{0};
    // The country's two letters as a little-endian word; 0 means none and
    // writes no record.
    std::uint16_t country = 0;
    // The address record's value before the key; a client leaves its global at
    // 0.
    std::uint32_t address = 0;
    Edition edition = Edition::STEAM;
    std::uint32_t time_stamp = BUILD_TIME_STAMP;
};

// The blob of `info`.
[[nodiscard]] VersionBlob encode_version_info(const VersionInfo& info);

// What a blob says (WA.exe reads it into a 48-byte record per player), with
// its defaults for records that are missing.
struct VersionRecord {
    std::int32_t tag0 = -1;
    std::int32_t version = std::numeric_limits<std::int32_t>::min();
    std::int32_t language = -1;
    std::uint32_t address = 0;
    std::uint16_t country = 0;
    // The version and address records come first, as the host writes them.
    bool normalised = false;
    std::uint32_t build = 0;
    std::uint32_t build_high = 0;  // the 8-byte build record's second word

    friend bool operator==(const VersionRecord&, const VersionRecord&) = default;
};

// The blob's C string as WA.exe reads it: the legacy short form, or the chain
// undone and then the records. A blob whose chain or records do not end
// exactly at its terminator gives the defaults. WA.exe reads a link and a
// record length as signed bytes and can step backwards: a chain that loops
// hangs it and one that steps before the blob reads outside it. Here a link or
// a length that does not move forward fails the chain (the defaults).
[[nodiscard]] VersionRecord decode_version_info(std::span<const std::uint8_t> blob);

// The blob the host keeps for a joining player (given the player's logic
// version and the IPv4 address the connection came from, as the socket's
// address holds it): the magic, the version record, the address record when
// the address is not 0, then an older build's tag-0 value, or the player's own
// records but the version (and the address, when one was written) while they
// fit 48 bytes; chained again. `blob` is the player info's, its last byte
// zeroed. A chain or records that do not end at the terminator copy nothing
// (WA.exe can hang or step back on some of them, as decode_version_info says).
[[nodiscard]] VersionBlob host_version_blob(const VersionBlob& blob, std::int32_t version, std::uint32_t address);

}  // namespace wh::protocol::lobby
