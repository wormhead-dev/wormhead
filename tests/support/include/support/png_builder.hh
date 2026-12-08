// SPDX-License-Identifier: GPL-3.0-or-later
// Builds PNG files chunk by chunk for the map tests: big-endian lengths,
// zlib's crc32 and compress2, as any PNG writer would, so each test shows
// the chunks it feeds the reader.
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <support/bytes_builder.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>
#include <utility>
#include <vector>
#include <zlib.h>

namespace wh::assets::test {

inline void put_big_endian(Bytes& out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}

inline std::uint32_t png_crc(std::span<const std::uint8_t> bytes) {
    return static_cast<std::uint32_t>(crc32(0, bytes.data(), static_cast<uInt>(bytes.size())));
}

// A zlib stream of `raw` (compress2, deflate level 9).
inline Bytes deflate_bytes(std::span<const std::uint8_t> raw) {
    // uLong is size_t on 64-bit Linux and narrower on Windows: name the size
    // first, so GCC sees no useless cast and MSVC no narrowing.
    const std::size_t raw_size = raw.size();
    uLongf size = compressBound(static_cast<uLong>(raw_size));
    Bytes out(size);
    compress2(out.data(), &size, raw.data(), static_cast<uLong>(raw_size), Z_BEST_COMPRESSION);
    out.resize(size);
    return out;
}

// A zlib stream of `raw` (at most 65535 bytes) in one stored block, then
// `empty_blocks` empty stored blocks and an empty final one, five bytes
// each: a stream whose length and layout a test sets to the byte.
inline Bytes stored_zlib(std::span<const std::uint8_t> raw, std::size_t empty_blocks = 0) {
    Bytes out{0x78, 0x01};
    const auto block = [&out](bool last, std::uint16_t length) {
        const auto inverse = static_cast<std::uint16_t>(~length);
        out.insert(out.end(), {static_cast<std::uint8_t>(last ? 1 : 0), static_cast<std::uint8_t>(length),
                               static_cast<std::uint8_t>(length >> 8), static_cast<std::uint8_t>(inverse),
                               static_cast<std::uint8_t>(inverse >> 8)});
    };
    block(false, static_cast<std::uint16_t>(raw.size()));
    out.insert(out.end(), raw.begin(), raw.end());

    for (std::size_t index = 0; index < empty_blocks; ++index) {
        block(false, 0);
    }

    block(true, 0);
    put_big_endian(out, static_cast<std::uint32_t>(adler32(1, raw.data(), static_cast<uInt>(raw.size()))));
    return out;
}

// Rows of one byte per pixel, each after the filter byte `filter`; the
// pixels are not filtered.
inline Bytes raw_rows(std::span<const std::uint8_t> pixels, std::uint32_t width, std::uint8_t filter = 0) {
    Bytes rows;

    for (std::size_t start = 0; start < pixels.size(); start += width) {
        rows.push_back(filter);
        rows.insert(rows.end(), pixels.begin() + static_cast<std::ptrdiff_t>(start),
                    pixels.begin() + static_cast<std::ptrdiff_t>(start + width));
    }

    return rows;
}

class PngBuilder {
public:
    PngBuilder() { bytes_ = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A}; }

    // A chunk with the right length and CRC; `crc_xor` spoils the CRC.
    PngBuilder& chunk(std::string_view name, std::span<const std::uint8_t> data, std::uint32_t crc_xor = 0) {
        put_big_endian(bytes_, static_cast<std::uint32_t>(data.size()));
        Bytes body;

        for (const char letter : name) {
            body.push_back(static_cast<std::uint8_t>(letter));
        }

        body.insert(body.end(), data.begin(), data.end());
        bytes_.insert(bytes_.end(), body.begin(), body.end());
        put_big_endian(bytes_, png_crc(body) ^ crc_xor);
        return *this;
    }

    PngBuilder& chunk(std::string_view name, std::initializer_list<std::uint8_t> data, std::uint32_t crc_xor = 0) {
        return chunk(name, std::span<const std::uint8_t>(data.begin(), data.size()), crc_xor);
    }

    PngBuilder& ihdr(std::uint32_t width, std::uint32_t height, std::uint8_t bit_depth = 8,
                     std::uint8_t colour_type = 3, std::uint8_t interlace = 0) {
        Bytes data;
        put_big_endian(data, width);
        put_big_endian(data, height);
        data.insert(data.end(), {bit_depth, colour_type, 0, 0, interlace});
        return chunk("IHDR", data);
    }

    PngBuilder& plte(std::span<const Rgb> colours) {
        Bytes data;

        for (const Rgb& colour : colours) {
            data.insert(data.end(), {colour.red, colour.green, colour.blue});
        }

        return chunk("PLTE", data);
    }

    // `stream` in IDAT chunks of `piece` bytes (one chunk when 0).
    PngBuilder& idat(std::span<const std::uint8_t> stream, std::size_t piece = 0) {
        if (piece == 0) {
            return chunk("IDAT", stream);
        }

        for (std::size_t start = 0; start < stream.size(); start += piece) {
            chunk("IDAT", stream.subspan(start, std::min(piece, stream.size() - start)));
        }

        return *this;
    }

    PngBuilder& iend() { return chunk("IEND", {}); }

    // Writes a raw length and name with no data or CRC after them.
    PngBuilder& bare_header(std::uint32_t length, std::string_view name) {
        put_big_endian(bytes_, length);

        for (const char letter : name) {
            bytes_.push_back(static_cast<std::uint8_t>(letter));
        }

        return *this;
    }

    [[nodiscard]] std::size_t size() const { return bytes_.size(); }

    [[nodiscard]] Bytes take() { return std::move(bytes_); }

private:
    Bytes bytes_;
};

}  // namespace wh::assets::test
