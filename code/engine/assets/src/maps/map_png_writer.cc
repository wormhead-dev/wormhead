// SPDX-License-Identifier: GPL-3.0-or-later
// write_map_png: the PNG the Map editor writes for a colour map, through
// libpng 1.4.19 and zlib 1.2.11, as the game writes it. zlib is 1.3.2 here;
// code/engine/assets/CMakeLists.txt says why its deflate makes 1.2.11's
// stream for these settings.
#include <wh/assets/maps/map.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>
#include <zlib.h>

namespace wh::assets {

namespace {

constexpr std::array<std::uint8_t, 8> PNG_SIGNATURE{0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};

using ChunkName = std::array<std::uint8_t, 4>;
constexpr ChunkName IHDR_CHUNK{'I', 'H', 'D', 'R'};
constexpr ChunkName WALV_CHUNK{'w', 'a', 'L', 'V'};
constexpr ChunkName PLTE_CHUNK{'P', 'L', 'T', 'E'};
constexpr ChunkName TRNS_CHUNK{'t', 'R', 'N', 'S'};
constexpr ChunkName IDAT_CHUNK{'I', 'D', 'A', 'T'};
constexpr ChunkName IEND_CHUNK{'I', 'E', 'N', 'D'};

// IHDR: 8 bits, a palette, no interlace.
constexpr std::uint8_t BIT_DEPTH = 8;
constexpr std::uint8_t PALETTE_COLOUR_TYPE = 3;
constexpr std::uint8_t DEFLATE_COMPRESSION = 0;
constexpr std::uint8_t ADAPTIVE_FILTERING = 0;
constexpr std::uint8_t NO_INTERLACE = 0;

// The editor sets level 9 (flags |= PNG_FLAG_ZLIB_CUSTOM_LEVEL, zlib_level
// 9). libpng 1.4 keeps its other defaults: a 32 KB window, memory level 8,
// and the default strategy, as a palette picture is never filtered.
constexpr int COMPRESSION_LEVEL = 9;
constexpr int WINDOW_BITS = 15;
constexpr int MEMORY_LEVEL = 8;
constexpr std::uint8_t FILTER_NONE = 0;

// tRNS: entry 0 is the transparent one, the others are opaque.
constexpr std::uint8_t TRANSPARENT_ALPHA = 0;
constexpr std::uint8_t OPAQUE_ALPHA = 0xFF;

constexpr std::size_t MAX_PALETTE_ENTRIES = 256;

void put_big_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value >> 24));
    out.push_back(static_cast<std::uint8_t>(value >> 16));
    out.push_back(static_cast<std::uint8_t>(value >> 8));
    out.push_back(static_cast<std::uint8_t>(value));
}

// png_write_chunk: the length, the name, the data, and the CRC of the name
// and the data.
void put_chunk(std::vector<std::uint8_t>& out, const ChunkName& name, std::span<const std::uint8_t> data) {
    put_big_u32(out, static_cast<std::uint32_t>(data.size()));
    const std::size_t named_start = out.size();
    out.insert(out.end(), name.begin(), name.end());
    out.insert(out.end(), data.begin(), data.end());
    const auto named = std::span(out).subspan(named_start);
    const uLong crc = crc32(0L, named.data(), static_cast<uInt>(named.size()));
    put_big_u32(out, static_cast<std::uint32_t>(crc));
}

// The rows as libpng 1.4 deflates them: each row behind its filter byte,
// one deflate(Z_NO_FLUSH) a row, then Z_FINISH (png_write_filtered_row,
// png_write_finish_row). libpng writes an IDAT each time its buffer fills
// and the rest after the stream ends, so the stream goes out in chunks of
// MAP_PNG_IDAT_BYTES and a last, shorter or equal one.
void put_image_data(std::vector<std::uint8_t>& out, const MapPicture& picture) {
    const std::size_t row_bytes = std::size_t{picture.width} + 1;
    z_stream stream{};
    deflateInit2(&stream, COMPRESSION_LEVEL, Z_DEFLATED, WINDOW_BITS, MEMORY_LEVEL, Z_DEFAULT_STRATEGY);
    // uLong is size_t on 64-bit Linux and narrower on Windows: name the size
    // first, so GCC sees no useless cast and MSVC no narrowing.
    const std::size_t raw_size = row_bytes * picture.height;
    std::vector<std::uint8_t> compressed(deflateBound(&stream, static_cast<uLong>(raw_size)));
    stream.next_out = compressed.data();
    stream.avail_out = static_cast<uInt>(compressed.size());

    std::vector<std::uint8_t> row(row_bytes);
    row[0] = FILTER_NONE;
    for (std::size_t y = 0; y < picture.height; ++y) {
        const auto pixels = std::span(picture.pixels).subspan(y * picture.width, picture.width);
        std::ranges::copy(pixels, row.begin() + 1);
        stream.next_in = row.data();
        stream.avail_in = static_cast<uInt>(row.size());
        deflate(&stream, Z_NO_FLUSH);
    }
    deflate(&stream, Z_FINISH);
    compressed.resize(stream.total_out);
    deflateEnd(&stream);

    for (std::size_t offset = 0; offset < compressed.size(); offset += MAP_PNG_IDAT_BYTES) {
        put_chunk(out, IDAT_CHUNK,
                  std::span(compressed).subspan(offset, std::min(MAP_PNG_IDAT_BYTES, compressed.size() - offset)));
    }
}

}  // namespace

std::optional<MapPngImage> write_map_png_image(const MapPicture& picture) {
    if (picture.pixels.size() != std::size_t{picture.width} * picture.height ||
        picture.palette_count > MAX_PALETTE_ENTRIES) {
        return std::nullopt;
    }

    MapPngImage image;
    image.before_header.assign(PNG_SIGNATURE.begin(), PNG_SIGNATURE.end());
    std::vector<std::uint8_t> ihdr;
    put_big_u32(ihdr, picture.width);
    put_big_u32(ihdr, picture.height);
    ihdr.insert(ihdr.end(), {BIT_DEPTH, PALETTE_COLOUR_TYPE, DEFLATE_COMPRESSION, ADAPTIVE_FILTERING, NO_INTERLACE});
    put_chunk(image.before_header, IHDR_CHUNK, ihdr);

    std::vector<std::uint8_t> plte;
    std::vector<std::uint8_t> trns;
    for (std::size_t entry = 0; entry < picture.palette_count; ++entry) {
        const Rgb& colour = picture.palette.at(entry);
        plte.insert(plte.end(), {colour.red, colour.green, colour.blue});
        trns.push_back(entry == 0 ? TRANSPARENT_ALPHA : OPAQUE_ALPHA);
    }
    put_chunk(image.after_header, PLTE_CHUNK, plte);
    put_chunk(image.after_header, TRNS_CHUNK, trns);
    put_image_data(image.after_header, picture);
    put_chunk(image.after_header, IEND_CHUNK, {});
    return image;
}

// The editor hands libpng its header as an unknown chunk placed after IHDR,
// so it comes before PLTE.
std::vector<std::uint8_t> write_map_png(const MapHeader& header, const MapPngImage& image) {
    std::vector<std::uint8_t> file = image.before_header;
    put_chunk(file, WALV_CHUNK, write_map_chunk(header));
    file.insert(file.end(), image.after_header.begin(), image.after_header.end());
    return file;
}

std::optional<std::vector<std::uint8_t>> write_map_png(const MapPicture& picture) {
    const auto image = write_map_png_image(picture);
    if (!image) {
        return std::nullopt;
    }
    return write_map_png(picture.header, *image);
}

}  // namespace wh::assets
