// SPDX-License-Identifier: GPL-3.0-or-later
// The three WAV readers: the match's samples, the front end's mmio reader
// and the music streams.
#include <wh/assets/sound/wav.hh>

#include <byte_stream.hh>

#include <algorithm>
#include <array>
#include <optional>

namespace wh::assets {

namespace {

constexpr std::uint32_t RIFF_TAG = 0x46464952;    // "RIFF"
constexpr std::uint32_t WAVE_TAG = 0x45564157;    // "WAVE"
constexpr std::uint32_t LIST_TAG = 0x5453494C;    // "LIST"
constexpr std::uint32_t FORMAT_TAG = 0x20746D66;  // "fmt "
constexpr std::uint32_t DATA_TAG = 0x61746164;    // "data"
constexpr std::size_t RIFF_HEADER_SIZE = 12;
constexpr std::size_t CHUNK_HEADER_SIZE = 8;
constexpr std::size_t WAVE_FORMAT_SIZE = 18;           // WAVEFORMATEX
constexpr std::size_t PCM_FORMAT_SIZE = 16;            // WAVEFORMAT + bits per sample
constexpr std::uint32_t MATCH_FORMAT_LIMIT = 18;       // the match reader's buffer
constexpr std::uint32_t FRONTEND_FORMAT_LIMIT = 1024;  // the front end reader's buffer
constexpr std::uint32_t STREAM_FORMAT_LIMIT = 0xFFFF;  // the stream reader allocates LOWORD(size)
constexpr std::uint16_t PCM = 1;
// IDirectSound::CreateSoundBuffer's documented limits.
constexpr std::uint32_t SMALLEST_BUFFER = 4;
constexpr std::uint32_t LARGEST_BUFFER = 0x0FFFFFFF;
constexpr std::uint32_t LOWEST_RATE = 100;
constexpr std::uint32_t HIGHEST_RATE = 200000;

std::uint32_t u32_or_zero(std::span<const std::uint8_t> input, std::size_t offset) {
    return u32_at(input, offset).value_or(0);
}

WaveFormat parse_format(std::span<const std::uint8_t, WAVE_FORMAT_SIZE> bytes) {
    ByteStream stream(bytes);
    WaveFormat format;
    // The span holds the whole structure, so every read succeeds.
    format.format_tag = stream.u16().value();
    format.channels = stream.u16().value();
    format.samples_per_second = stream.u32().value();
    format.average_bytes_per_second = stream.u32().value();
    format.block_align = stream.u16().value();
    format.bits_per_sample = stream.u16().value();
    format.extra_size = stream.u16().value();
    return format;
}

// The format bytes of a "fmt " chunk, the rest of the 18 zero.
WaveFormat format_from(std::span<const std::uint8_t> chunk) {
    std::array<std::uint8_t, WAVE_FORMAT_SIZE> bytes{};
    std::ranges::copy(chunk.first(std::min(chunk.size(), WAVE_FORMAT_SIZE)), bytes.begin());
    return parse_format(bytes);
}

// What IDirectSound::CreateSoundBuffer refuses, by DirectSound's documented rules.
std::optional<WavError> direct_sound_refuses(const WaveFormat& format, std::uint32_t size) {
    if (size < SMALLEST_BUFFER || size > LARGEST_BUFFER) {
        return WavError::BAD_DATA_SIZE;
    }

    const bool supported = format.format_tag == PCM && (format.channels == 1 || format.channels == 2) &&
                           (format.bits_per_sample == 8 || format.bits_per_sample == 16) &&
                           format.samples_per_second >= LOWEST_RATE && format.samples_per_second <= HIGHEST_RATE &&
                           format.block_align == format.channels * format.bits_per_sample / 8;
    if (!supported) {
        return WavError::UNSUPPORTED_FORMAT;
    }

    return std::nullopt;
}

std::span<const std::uint8_t> bytes_present(std::span<const std::uint8_t> input, std::size_t offset,
                                            std::uint32_t size) {
    if (offset >= input.size()) {
        return {};
    }

    return input.subspan(offset, std::min<std::size_t>(size, input.size() - offset));
}

// The match's samples: a walk of the chunks from the start of the file.
std::expected<Wav, WavError> read_match(std::span<const std::uint8_t> input) {
    if (input.size() < RIFF_HEADER_SIZE) {
        return std::unexpected(WavError::TRUNCATED_HEADER);
    }

    if (u32_or_zero(input, 0) != RIFF_TAG || u32_or_zero(input, 8) != WAVE_TAG) {
        return std::unexpected(WavError::NOT_RIFF_WAVE);
    }

    // ftell() + size, both 32-bit; the loop compares signed, each chunk unsigned.
    const std::uint32_t riff_end = 8 + u32_or_zero(input, 4);
    const auto ends_before = [&](std::uint64_t position) {
        return static_cast<std::int32_t>(position) < static_cast<std::int32_t>(riff_end);
    };
    std::uint64_t position = RIFF_HEADER_SIZE;
    std::optional<WaveFormat> format;
    while (ends_before(position)) {
        if (position + CHUNK_HEADER_SIZE > input.size()) {
            return std::unexpected(WavError::TRUNCATED_RIFF);
        }

        const auto at = static_cast<std::size_t>(position);
        const std::uint32_t tag = u32_or_zero(input, at);
        const std::uint32_t size = u32_or_zero(input, at + 4);
        const std::uint64_t body = position + CHUNK_HEADER_SIZE;
        // WA.exe adds in 32 bits; a size that wraps lands it on an earlier
        // chunk and it loops forever, so the true end is used here.
        const std::uint64_t next = (body + size + 1) & ~std::uint64_t{1};
        if (next > riff_end) {
            return std::unexpected(WavError::CHUNK_PAST_RIFF_END);
        }

        if (tag == FORMAT_TAG) {
            if (size > MATCH_FORMAT_LIMIT) {
                return std::unexpected(WavError::FORMAT_CHUNK_TOO_LARGE);
            }

            format = format_from(bytes_present(input, static_cast<std::size_t>(body), size));
        } else if (tag == DATA_TAG) {
            if (!format) {
                return std::unexpected(WavError::DATA_BEFORE_FORMAT);
            }

            if (const auto refused = direct_sound_refuses(*format, size)) {
                return std::unexpected(*refused);
            }

            return Wav{.format = *format,
                       .data_offset = static_cast<std::size_t>(body),
                       .data_size = size,
                       .samples = bytes_present(input, static_cast<std::size_t>(body), size)};
        }

        position = next;
    }

    return std::unexpected(WavError::NO_DATA);
}

struct Chunk {
    std::uint32_t tag = 0;
    std::uint32_t size = 0;
    std::size_t body = 0;        // offset of the chunk's data
    std::uint32_t form = 0;      // RIFF and LIST: their form type
};

// mmioDescend: the first chunk from `position` (with `wanted`, the first of
// that tag; with `riff_form`, the first RIFF of that form) that starts before
// `end`, skipping chunks by their padded size.
std::optional<Chunk> descend(std::span<const std::uint8_t> input, std::uint64_t start, std::uint64_t end,
                             std::optional<std::uint32_t> wanted, std::optional<std::uint32_t> riff_form) {
    if (start > input.size()) {
        return std::nullopt;
    }

    auto position = static_cast<std::size_t>(start);
    while (position < end && input.size() - position >= CHUNK_HEADER_SIZE) {
        Chunk chunk{.tag = u32_or_zero(input, position),
                    .size = u32_or_zero(input, position + 4),
                    .body = position + CHUNK_HEADER_SIZE,
                    .form = 0};
        if (chunk.tag == RIFF_TAG || chunk.tag == LIST_TAG) {
            if (input.size() - chunk.body < 4) {
                return std::nullopt;
            }

            chunk.form = u32_or_zero(input, chunk.body);
        }

        const bool found =
            riff_form ? chunk.tag == RIFF_TAG && chunk.form == *riff_form : !wanted || chunk.tag == *wanted;
        if (found) {
            return chunk;
        }

        const std::uint64_t next = std::uint64_t{chunk.body} + chunk.size + (chunk.size & 1u);
        if (next > input.size()) {
            return std::nullopt;
        }

        position = static_cast<std::size_t>(next);
    }

    return std::nullopt;
}

std::uint64_t riff_end(const Chunk& riff) { return std::uint64_t{riff.body} + riff.size; }

// The front end's: the first RIFF WAVE anywhere, "fmt " in it, "data" after
// "fmt ".
std::expected<Wav, WavError> read_frontend(std::span<const std::uint8_t> input) {
    const auto riff = descend(input, 0, input.size(), std::nullopt, WAVE_TAG);
    if (!riff) {
        return std::unexpected(WavError::NOT_RIFF_WAVE);
    }

    const auto format_chunk = descend(input, riff->body + 4, riff_end(*riff), FORMAT_TAG, std::nullopt);
    if (!format_chunk) {
        return std::unexpected(WavError::NO_FORMAT);
    }

    const auto format_bytes = bytes_present(input, format_chunk->body, format_chunk->size);
    if (format_chunk->size > FRONTEND_FORMAT_LIMIT && format_bytes.size() > FRONTEND_FORMAT_LIMIT) {
        return std::unexpected(WavError::FORMAT_CHUNK_TOO_LARGE);
    }

    if (format_bytes.size() != format_chunk->size) {
        return std::unexpected(WavError::TRUNCATED_FORMAT);
    }

    if (format_chunk->size < PCM_FORMAT_SIZE) {
        return std::unexpected(WavError::FORMAT_CHUNK_TOO_SMALL);
    }

    WaveFormat format = format_from(format_bytes);

    if (format_chunk->size < WAVE_FORMAT_SIZE) {
        format.extra_size = 0;  // unset in the game; DirectSound ignores it for PCM
    }

    if (format.format_tag != PCM) {
        return std::unexpected(WavError::NOT_PCM);
    }

    const std::uint64_t after_format =
        std::uint64_t{format_chunk->body} + format_chunk->size + (format_chunk->size & 1u);
    const auto data = descend(input, after_format, riff_end(*riff), DATA_TAG, std::nullopt);
    if (!data) {
        return std::unexpected(WavError::NO_DATA);
    }

    if (data->size == 0) {
        return std::unexpected(WavError::EMPTY_DATA);
    }

    if (const auto refused = direct_sound_refuses(format, data->size)) {
        return std::unexpected(*refused);
    }

    const auto samples = bytes_present(input, data->body, data->size);
    if (samples.size() != data->size) {
        return std::unexpected(WavError::TRUNCATED_DATA);
    }

    return Wav{.format = format, .data_offset = data->body, .data_size = data->size, .samples = samples};
}

// The music's: RIFF WAVE first, "fmt " and "data" anywhere in it.
std::expected<Wav, WavError> read_stream(std::span<const std::uint8_t> input) {
    const auto riff = descend(input, 0, input.size(), std::nullopt, std::nullopt);
    if (!riff || riff->tag != RIFF_TAG || riff->form != WAVE_TAG) {
        return std::unexpected(WavError::NOT_RIFF_WAVE);
    }

    const auto format_chunk = descend(input, riff->body + 4, riff_end(*riff), FORMAT_TAG, std::nullopt);
    if (!format_chunk) {
        return std::unexpected(WavError::NO_FORMAT);
    }

    const auto format_bytes = bytes_present(input, format_chunk->body, format_chunk->size);
    if (format_chunk->size > STREAM_FORMAT_LIMIT && format_bytes.size() > (format_chunk->size & STREAM_FORMAT_LIMIT)) {
        return std::unexpected(WavError::FORMAT_CHUNK_TOO_LARGE);
    }

    if (format_bytes.size() != format_chunk->size) {
        return std::unexpected(WavError::TRUNCATED_FORMAT);
    }

    const WaveFormat format = format_from(format_bytes);
    if (format.format_tag != PCM) {
        return std::unexpected(WavError::NOT_PCM);
    }

    const auto data = descend(input, riff->body + 4, riff_end(*riff), DATA_TAG, std::nullopt);
    if (!data) {
        return std::unexpected(WavError::NO_DATA);
    }

    if (data->size < STREAM_UNPLAYED_TAIL) {
        return std::unexpected(WavError::STREAM_TOO_SHORT);
    }

    return Wav{.format = format,
               .data_offset = data->body,
               .data_size = data->size,
               .samples = bytes_present(input, data->body, data->size)};
}

}  // namespace

std::expected<Wav, WavError> read_wav(std::span<const std::uint8_t> input, WavReader reader) {
    switch (reader) {
    case WavReader::FRONTEND:
        return read_frontend(input);
    case WavReader::STREAM:
        return read_stream(input);
    default:  // WavReader::MATCH
        return read_match(input);
    }
}

std::vector<std::int16_t> pcm16_samples(const Wav& wav) {
    std::vector<std::int16_t> samples;

    if (wav.format.bits_per_sample == 8) {
        for (const std::uint8_t value : wav.samples) {
            samples.push_back(static_cast<std::int16_t>((value - 128) * 256));
        }

        return samples;
    }

    for (std::size_t offset = 0; offset + 1 < wav.samples.size(); offset += 2) {
        samples.push_back(static_cast<std::int16_t>(wav.samples[offset] | (wav.samples[offset + 1] << 8)));
    }

    return samples;
}

}  // namespace wh::assets
