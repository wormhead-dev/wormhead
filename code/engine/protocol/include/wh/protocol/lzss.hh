// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lzss -- the LZSS codec WA.exe 3.8.1 uses for network packet
// bodies, byte-exact in both directions.
//
// The stream interleaves control bits and raw bytes. Control bits are packed
// most significant bit first into "bit bytes"; the first byte of the stream
// is one, and whenever one fills up the next is reserved at the current end
// of the stream. The codes are:
//   literal run   0, (count - 1) in 8 bits, then `count` raw bytes (1-256)
//   short match   1, (length - 2) in 4 bits, (distance - 1) in 8 bits
//                 (length 3-17, distance 1-255; the copy may overlap itself)
//   long match    1, 0 in 4 bits, distance in 8 bits, (length - 18) in 8 bits
//                 (length 18-273)
//   end           1, 0 in 4 bits, 0 in 8 bits
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wh::protocol::lzss {

// The decoder never writes more than this many bytes.
inline constexpr std::size_t MAX_DECODED_SIZE = 1024;
inline constexpr std::size_t MAX_MATCH_LENGTH = 273;
inline constexpr std::size_t WINDOW_SIZE = 255;

// Any input length works (WA.exe compresses at most 1,017 bytes).
std::vector<std::uint8_t> compress(std::span<const std::uint8_t> input);

enum class DecodeFailure : std::uint8_t {
    TRUNCATED_SHORT_MATCH,  // the distance of a short match runs past the input
    TRUNCATED_LONG_MATCH,   // the length of a long match runs past the input
    DISTANCE_BEFORE_START,  // a match reaches before the first decoded byte
    OUTPUT_LIMIT,          // a match or literal run would pass max_decoded_size
    TRUNCATED_LITERAL_RUN,  // the literal count runs past the input
    LITERAL_RUN_PAST_INPUT,  // a literal run does not leave a byte of input after it
};

struct DecodeError {
    DecodeFailure failure;
    std::size_t produced;  // bytes written before the failure (WA.exe returns ~produced)
};

// Decodes `packet` into `out` and returns the decoded length. On failure the
// bytes already decoded stay in `out`; nothing past them is written. Input
// that ends without an end marker reads as all-ones bits of -128, exactly as
// WA.exe's bit reader does, so the next field fails or ends the stream.
std::expected<std::size_t, DecodeError> decompress(std::span<const std::uint8_t> packet,
                                                   std::span<std::uint8_t, MAX_DECODED_SIZE> out);

// WA.exe's own return value: the length, or ~produced on failure.
std::int32_t original_result(const std::expected<std::size_t, DecodeError>& result);

}  // namespace wh::protocol::lzss
