// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::wav -- the RIFF WAVE files WA.exe 3.8.1 plays, read the way
// each of its three readers reads them:
//   MATCH     the match's samples: effects and team speech
//   FRONTEND  the front end's (winmm mmio): front-end samples, fanfares and
//             previews
//   STREAM    the music in DATA\Streams
// None converts anything: the file's format and its data go to DirectSound
// as they are. Chunks other than "fmt " and "data" are skipped, an odd chunk
// together with its pad byte.
//
// The readers differ: MATCH needs the RIFF at the start, takes a "fmt " of
// at most 18 bytes (zero-filled) and checks no format itself; FRONTEND finds
// the first RIFF WAVE anywhere and wants PCM; STREAM wants the RIFF first,
// PCM, and finds "data" anywhere in it. Where WA.exe leaves the format to
// DirectSound, this library applies DirectSound's documented rules
// (UNSUPPORTED_FORMAT, BAD_DATA_SIZE) and says so.
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wh::assets {

// WAVEFORMATEX, as WA.exe hands it to DirectSound.
struct WaveFormat {
    std::uint16_t format_tag = 0;  // 1: PCM
    std::uint16_t channels = 0;
    std::uint32_t samples_per_second = 0;
    std::uint32_t average_bytes_per_second = 0;
    std::uint16_t block_align = 0;
    std::uint16_t bits_per_sample = 0;  // 8: unsigned, 16: signed little endian
    std::uint16_t extra_size = 0;       // cbSize; 0 for a 16-byte "fmt "
};

enum class WavReader : std::uint8_t {
    MATCH,
    FRONTEND,
    STREAM,
};

struct Wav {
    WaveFormat format;
    std::size_t data_offset = 0;  // where the samples start in the file
    std::uint32_t data_size = 0;  // the size "data" declares: the DirectSound buffer's size
    // The sample bytes the file holds. MATCH and STREAM play a short "data"
    // as far as it goes (the rest of a MATCH buffer is whatever DirectSound
    // put there); FRONTEND refuses it.
    std::span<const std::uint8_t> samples;
};

// A stream never plays the last 256 bytes of its data, and a looping stream
// starts again 4 bytes in.
inline constexpr std::uint32_t STREAM_UNPLAYED_TAIL = 256;
inline constexpr std::uint32_t STREAM_LOOP_START = 4;

enum class WavError : std::uint8_t {
    TRUNCATED_HEADER,          // under 12 bytes (MATCH compares unset bytes)
    NOT_RIFF_WAVE,             // no RIFF WAVE where the reader looks for it
    CHUNK_PAST_RIFF_END,       // MATCH: a chunk's padded end lies past the RIFF's end
    TRUNCATED_RIFF,            // MATCH: the walk reaches the end of the file inside the RIFF before "data"
                               // (WA.exe reuses the last chunk header: it fails, loads nothing or hangs)
    NO_FORMAT,                 // no "fmt " where the reader looks for it
    FORMAT_CHUNK_TOO_LARGE,    // MATCH over 18 bytes; FRONTEND over 1024 (the game crashes); STREAM over 0xFFFF
    FORMAT_CHUNK_TOO_SMALL,    // FRONTEND under 16 bytes (the rest is unset)
    TRUNCATED_FORMAT,          // FRONTEND, STREAM: the "fmt " runs past the file (FRONTEND crashes the game)
    DATA_BEFORE_FORMAT,        // MATCH: "data" before any "fmt "
    NO_DATA,                   // no "data" (MATCH counts the sample as loaded and plays nothing)
    NOT_PCM,                   // FRONTEND, STREAM: the format tag is not 1
    UNSUPPORTED_FORMAT,        // MATCH: not PCM, 1-2 channels, 8 or 16 bits, 100-200000 Hz, consistent sizes
    EMPTY_DATA,                // FRONTEND: a "data" of 0 bytes
    BAD_DATA_SIZE,             // MATCH, FRONTEND: data under 4 or over 0x0FFFFFFF bytes (DirectSound's limits)
    TRUNCATED_DATA,            // FRONTEND: the data runs past the file
    STREAM_TOO_SHORT,          // STREAM: data under 256 bytes (WA.exe's read clamp underflows)
};

// Reads `input` with `reader`'s rules, never past `input`.
[[nodiscard]] std::expected<Wav, WavError> read_wav(std::span<const std::uint8_t> input, WavReader reader);

// The samples as signed 16-bit values, interleaved: 8-bit (x - 128) << 8,
// 16-bit as stored. A last odd byte of 16-bit data is dropped.
[[nodiscard]] std::vector<std::int16_t> pcm16_samples(const Wav& wav);

}  // namespace wh::assets
