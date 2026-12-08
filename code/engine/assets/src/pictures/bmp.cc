// SPDX-License-Identifier: GPL-3.0-or-later
// Front-end BMPs: Windows' reader as the game uses it, WA.exe's own decoder
// (the header, the colour table, raw 1, 4 and 8-bit rows and both run-length
// codings) and the sprite pictures' palette remap.
#include <wh/assets/pictures/bmp.hh>

#include <byte_stream.hh>

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <limits>

namespace wh::assets {

namespace {

constexpr std::size_t FILE_HEADER_SIZE = 14;
constexpr std::size_t INFO_HEADER_SIZE = 40;
constexpr std::size_t COLOUR_TABLE_OFFSET = FILE_HEADER_SIZE + INFO_HEADER_SIZE;  // 54
constexpr std::size_t COLOUR_ENTRY_SIZE = 4;
constexpr std::size_t PIXEL_OFFSET_AT = 10;  // bfOffBits
constexpr std::size_t COLOURS_USED_AT = 46;  // biClrUsed
constexpr std::array<std::uint32_t, 3> WINDOWS_HEADER_SIZES{40, 108, 124};
constexpr std::uint16_t EIGHT_BITS = 8;
constexpr std::uint16_t FOUR_BITS = 4;
constexpr std::uint16_t ONE_BIT = 1;
constexpr std::uint16_t TRUE_COLOUR_BITS = 24;
constexpr std::uint16_t TRUE_COLOUR_ALPHA_BITS = 32;
constexpr std::uint32_t NEGATIVE_COUNT = 0x80000000;
// The most pixels a run-length code pair can write.
constexpr std::uint64_t PIXELS_PER_CODE_BYTE = 128;
// RLE escape codes after a zero count.
constexpr std::uint8_t RLE_END_OF_ROW = 0;
constexpr std::uint8_t RLE_END_OF_PICTURE = 1;
constexpr std::uint8_t RLE_DELTA = 2;
// The RLE4 decoder decodes each row into a scratch row of 4 * width + 28
// bytes.
constexpr std::size_t RLE4_SCRATCH_FACTOR = 4;
constexpr std::size_t RLE4_SCRATCH_EXTRA = 28;
// The remap's weights for green and blue.
constexpr double GREEN_WEIGHT = static_cast<double>(1.2f);
constexpr double BLUE_WEIGHT = static_cast<double>(0.8f);

struct Header {
    std::uint32_t pixel_offset = 0;
    std::uint32_t info_size = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::uint16_t planes = 0;
    std::uint16_t bits = 0;
    BmpCompression compression = BmpCompression::UNCOMPRESSED;
    std::uint32_t colours_used = 0;
};

std::expected<Header, BmpError> parse_header(std::span<const std::uint8_t> file) {
    if (file.size() < 2 || file[0] != 'B' || file[1] != 'M') {
        return std::unexpected(BmpError::NOT_BMP);
    }

    if (file.size() < COLOUR_TABLE_OFFSET) {
        return std::unexpected(BmpError::TRUNCATED_HEADER);
    }

    ByteStream stream(file);
    Header header;
    stream.seek(PIXEL_OFFSET_AT);
    header.pixel_offset = stream.u32().value_or(0);
    header.info_size = stream.u32().value_or(0);
    header.width = std::bit_cast<std::int32_t>(stream.u32().value_or(0));
    header.height = std::bit_cast<std::int32_t>(stream.u32().value_or(0));
    header.planes = stream.u16().value_or(0);
    header.bits = stream.u16().value_or(0);
    header.compression = static_cast<BmpCompression>(stream.u32().value_or(0));
    stream.seek(COLOURS_USED_AT);
    header.colours_used = stream.u32().value_or(0);
    return header;
}

// Rows padded to 4 bytes, as both the DIB and WA's decoders step them.
std::uint64_t padded_row(std::int32_t width, std::uint16_t bits) {
    return ((static_cast<std::uint64_t>(width) * bits + 31) / 32) * 4;
}

std::vector<Rgb> read_colour_table(std::span<const std::uint8_t> file, std::size_t offset, std::size_t count) {
    std::vector<Rgb> table;

    for (std::size_t index = 0; index < count; ++index) {
        const auto entry = file.subspan(offset + index * COLOUR_ENTRY_SIZE, COLOUR_ENTRY_SIZE);
        table.push_back(Rgb{entry[2], entry[1], entry[0]});  // stored blue, green, red
    }

    return table;
}

std::expected<BmpPicture, BmpError> read_windows(std::span<const std::uint8_t> file, const Header& header) {
    if (std::ranges::find(WINDOWS_HEADER_SIZES, header.info_size) == WINDOWS_HEADER_SIZES.end() || header.planes != 1) {
        return std::unexpected(BmpError::UNSUPPORTED_HEADER);
    }

    if (header.bits != EIGHT_BITS) {
        return std::unexpected(BmpError::NOT_8_BIT);
    }

    if (header.compression != BmpCompression::UNCOMPRESSED) {
        return std::unexpected(BmpError::UNSUPPORTED_COMPRESSION);
    }

    if (header.height < 0) {
        return std::unexpected(BmpError::TOP_DOWN_UNSUPPORTED);
    }

    if (header.height == 0 || header.width <= 0) {
        return std::unexpected(BmpError::EMPTY_IMAGE);
    }

    const std::size_t count = header.colours_used == 0 ? BMP_PALETTE_SIZE : header.colours_used;
    if (count > BMP_PALETTE_SIZE) {
        return std::unexpected(BmpError::TOO_MANY_COLOURS);
    }

    const std::uint64_t table_offset = FILE_HEADER_SIZE + std::uint64_t{header.info_size};
    const std::uint64_t table_end = table_offset + count * COLOUR_ENTRY_SIZE;
    if (table_end > file.size()) {
        return std::unexpected(BmpError::TRUNCATED_HEADER);
    }

    const std::uint64_t offset = header.pixel_offset != 0 ? header.pixel_offset : table_end;
    const std::uint64_t stride = padded_row(header.width, EIGHT_BITS);
    const std::uint64_t end = offset + stride * static_cast<std::uint64_t>(header.height);
    if (end > file.size()) {
        return std::unexpected(BmpError::TRUNCATED_PIXELS);
    }

    BmpPicture picture;
    picture.width = header.width;
    picture.height = header.height;
    picture.source_bits = EIGHT_BITS;
    picture.colour_table = read_colour_table(file, static_cast<std::size_t>(table_offset), count);
    const auto width = static_cast<std::size_t>(header.width);
    const auto height = static_cast<std::size_t>(header.height);
    picture.pixels.reserve(width * height);

    for (std::size_t y = 0; y < height; ++y) {
        // The game starts at the DIB's last row.
        const std::uint64_t row_start = offset + stride * (height - 1 - y);
        const auto row = file.subspan(static_cast<std::size_t>(row_start), width);
        picture.pixels.insert(picture.pixels.end(), row.begin(), row.end());
    }

    // The DIB section takes each pixel by its colour: the first entry of it.
    std::array<std::uint8_t, BMP_PALETTE_SIZE> first_of_colour{};

    for (std::size_t index = 0; index < count; ++index) {
        // find_if: MSVC's vectorized find refuses a 3-byte element.
        const Rgb colour = picture.colour_table[index];
        const auto first =
            std::ranges::find_if(picture.colour_table, [&](const Rgb& entry) { return entry == colour; });
        first_of_colour[index] = static_cast<std::uint8_t>(first - picture.colour_table.begin());
    }

    for (std::uint8_t& pixel : picture.pixels) {
        if (pixel >= count) {
            return std::unexpected(BmpError::PIXEL_PAST_COLOUR_TABLE);
        }

        pixel = first_of_colour[pixel];
    }

    const std::uint64_t trailing = file.size() - end;
    picture.trailing_bytes = static_cast<std::size_t>(trailing);
    return picture;
}

// The output of WA's decoders: rows top first, and which pixels were set.
struct Decoding {
    std::size_t width = 0;
    std::size_t height = 0;
    std::vector<std::uint8_t> pixels;
    std::vector<bool> written;

    void set(std::size_t file_row, std::size_t x, std::uint8_t value) {
        // File row y is output row height - 1 - y.
        const std::size_t at = (height - 1 - file_row) * width + x;
        pixels[at] = value;
        written[at] = true;
    }
};

// Raw rows bottom-up, each padded to 4 bytes; a 1-bit pixel is index 0 or 1
// (MSB first), a 4-bit one its nibble (high first).
std::expected<void, BmpError> decode_raw(std::span<const std::uint8_t> file, std::size_t offset, std::uint16_t bits,
                                         Decoding& out) {
    const std::uint64_t stride = padded_row(static_cast<std::int32_t>(out.width), bits);
    const std::uint64_t row_bytes = (static_cast<std::uint64_t>(out.width) * bits + 7) / 8;

    // read_wa refuses height 0 before decoding.
    if (offset + stride * (out.height - 1) + row_bytes > file.size()) {
        return std::unexpected(BmpError::TRUNCATED_PIXELS);
    }

    for (std::size_t y = 0; y < out.height; ++y) {
        const std::uint64_t row_start = offset + stride * y;
        const auto row = file.subspan(static_cast<std::size_t>(row_start), static_cast<std::size_t>(row_bytes));

        for (std::size_t x = 0; x < out.width; ++x) {
            std::uint8_t value = 0;

            if (bits == EIGHT_BITS) {
                value = row[x];
            } else if (bits == FOUR_BITS) {
                value = static_cast<std::uint8_t>(x % 2 == 0 ? row[x / 2] >> 4 : row[x / 2] & 0x0F);
            } else {
                value = (row[x / 8] & (0x80 >> (x % 8))) != 0 ? std::uint8_t{1} : std::uint8_t{0};
            }

            out.set(y, x, value);
        }
    }

    return {};
}

// RLE8: per file row the pen only advances; "00 00" ends the row, "00 01"
// and "00 02" end the picture, "00 n" copies n bytes (word aligned), "n v"
// repeats v.
std::expected<void, BmpError> decode_rle8(std::span<const std::uint8_t> file, std::size_t offset, Decoding& out,
                                          bool& delta_ended) {
    ByteStream stream(file);
    stream.seek(offset);

    for (std::size_t y = 0; y < out.height; ++y) {
        std::size_t x = 0;

        while (true) {
            const auto count = stream.u8();
            const auto value = stream.u8();
            if (!count || !value) {
                return std::unexpected(BmpError::TRUNCATED_PIXELS);
            }

            if (*count != 0) {
                if (x + *count > out.width) {
                    return std::unexpected(BmpError::RLE_RUN_PAST_ROW);
                }

                for (std::size_t index = 0; index < *count; ++index) {
                    out.set(y, x++, *value);
                }

                continue;
            }

            if (*value == RLE_END_OF_ROW) {
                break;
            }

            if (*value == RLE_END_OF_PICTURE || *value == RLE_DELTA) {
                delta_ended = *value == RLE_DELTA;
                return {};
            }

            const auto literal = stream.take(*value);
            if (!literal) {
                return std::unexpected(BmpError::TRUNCATED_PIXELS);
            }

            if (x + *value > out.width) {
                return std::unexpected(BmpError::RLE_RUN_PAST_ROW);
            }

            for (const std::uint8_t pixel : *literal) {
                out.set(y, x++, pixel);
            }

            if (*value % 2 != 0) {
                static_cast<void>(stream.u8());
            }
        }
    }

    return {};
}

// RLE4: each row is decoded into a scratch row that is never cleared, so
// pixels a row leaves unset repeat the row before; "00 00" and "00 01" copy
// the row (the second then stops), "00 02" stops at once.
std::expected<void, BmpError> decode_rle4(std::span<const std::uint8_t> file, std::size_t offset, Decoding& out,
                                          bool& delta_ended) {
    ByteStream stream(file);
    stream.seek(offset);
    std::vector<std::optional<std::uint8_t>> scratch(RLE4_SCRATCH_FACTOR * out.width + RLE4_SCRATCH_EXTRA);
    const auto nibble = [](std::uint8_t byte, std::size_t index) {
        return static_cast<std::uint8_t>(index % 2 == 0 ? byte >> 4 : byte & 0x0F);
    };

    for (std::size_t y = 0; y < out.height; ++y) {
        std::size_t x = 0;
        bool last_row = false;

        while (true) {
            const auto count = stream.u8();
            const auto value = stream.u8();
            if (!count || !value) {
                return std::unexpected(BmpError::TRUNCATED_PIXELS);
            }

            if (*count != 0) {
                if (x + *count > scratch.size()) {
                    return std::unexpected(BmpError::RLE_RUN_PAST_ROW);
                }

                for (std::size_t index = 0; index < *count; ++index) {
                    scratch[x++] = nibble(*value, index);
                }

                continue;
            }

            if (*value == RLE_END_OF_ROW) {
                break;
            }

            if (*value == RLE_END_OF_PICTURE) {
                last_row = true;
                break;
            }

            if (*value == RLE_DELTA) {
                delta_ended = true;
                return {};
            }

            const std::size_t bytes = (*value + 1u) / 2;
            const auto literal = stream.take(bytes);
            if (!literal) {
                return std::unexpected(BmpError::TRUNCATED_PIXELS);
            }

            if (x + *value > scratch.size()) {
                return std::unexpected(BmpError::RLE_RUN_PAST_ROW);
            }

            for (std::size_t index = 0; index < *value; ++index) {
                scratch[x++] = nibble((*literal)[index / 2], index);
            }

            if (bytes % 2 != 0) {
                static_cast<void>(stream.u8());
            }
        }

        for (std::size_t column = 0; column < out.width; ++column) {
            if (const auto pixel = scratch[column]) {
                out.set(y, column, *pixel);
            }
        }

        if (last_row) {
            return {};
        }
    }

    return {};
}

std::expected<BmpPicture, BmpError> read_wa(std::span<const std::uint8_t> file, const Header& header) {
    if (header.info_size < INFO_HEADER_SIZE) {
        return std::unexpected(BmpError::UNSUPPORTED_HEADER);
    }

    BmpPicture picture;

    if (header.bits <= EIGHT_BITS) {
        // The colour table: biClrUsed or 1 << bits entries from offset 54; a
        // count with bit 31 set copies nothing.
        std::uint64_t count = header.colours_used != 0 ? header.colours_used : (std::uint64_t{1} << header.bits);
        if (count >= NEGATIVE_COUNT) {
            count = 0;
        }

        if (count > BMP_PALETTE_SIZE) {
            return std::unexpected(BmpError::TOO_MANY_COLOURS);
        }

        if (COLOUR_TABLE_OFFSET + count * COLOUR_ENTRY_SIZE > file.size()) {
            return std::unexpected(BmpError::TRUNCATED_HEADER);
        }

        picture.colour_table = read_colour_table(file, COLOUR_TABLE_OFFSET, static_cast<std::size_t>(count));
        picture.colour_table_at_54 = header.info_size != INFO_HEADER_SIZE;
    }

    if (header.height < 0) {
        return std::unexpected(BmpError::TOP_DOWN_UNSUPPORTED);
    }

    if (header.height == 0 || header.width <= 0) {
        return std::unexpected(BmpError::EMPTY_IMAGE);
    }

    if (header.bits == TRUE_COLOUR_BITS || header.bits == TRUE_COLOUR_ALPHA_BITS) {
        return std::unexpected(BmpError::NOT_PALETTED);
    }

    if (header.bits != ONE_BIT && header.bits != FOUR_BITS && header.bits != EIGHT_BITS) {
        return std::unexpected(BmpError::UNSUPPORTED_BIT_DEPTH);
    }

    if (header.pixel_offset >= file.size()) {
        return std::unexpected(BmpError::TRUNCATED_PIXELS);
    }

    const bool run_length = header.compression != BmpCompression::UNCOMPRESSED && header.bits != ONE_BIT;
    const std::uint64_t pixel_count =
        static_cast<std::uint64_t>(header.width) * static_cast<std::uint64_t>(header.height);
    const std::uint64_t available = file.size() - header.pixel_offset;
    if (run_length && pixel_count > available * PIXELS_PER_CODE_BYTE) {
        return std::unexpected(BmpError::UNWRITTEN_PIXELS);  // too few codes to set every pixel
    }

    if (!run_length && pixel_count > available * 8) {
        return std::unexpected(BmpError::TRUNCATED_PIXELS);
    }

    // The decoders index the pixels in size_t: past this limit (or 2^32 on
    // Win32) WA.exe's single allocation fails long before.
    if (pixel_count > MAX_BMP_PIXELS) {
        return std::unexpected(BmpError::TOO_LARGE);
    }

    Decoding out;
    out.width = static_cast<std::size_t>(header.width);
    out.height = static_cast<std::size_t>(header.height);
    out.pixels.assign(static_cast<std::size_t>(pixel_count), 0);
    out.written.assign(static_cast<std::size_t>(pixel_count), false);
    std::expected<void, BmpError> decoded;

    if (!run_length) {
        decoded = decode_raw(file, header.pixel_offset, header.bits, out);
    } else if (header.bits == FOUR_BITS) {
        decoded = decode_rle4(file, header.pixel_offset, out, picture.rle_delta_ends_picture);
    } else {
        picture.compression_read_as_rle = header.compression != BmpCompression::RLE8;
        decoded = decode_rle8(file, header.pixel_offset, out, picture.rle_delta_ends_picture);
    }

    if (!decoded) {
        return std::unexpected(decoded.error());
    }

    if (!std::ranges::all_of(out.written, [](bool written) { return written; })) {
        return std::unexpected(BmpError::UNWRITTEN_PIXELS);
    }

    picture.width = header.width;
    picture.height = header.height;
    picture.source_bits = header.bits;
    picture.pixels = std::move(out.pixels);

    if (!run_length) {
        const std::uint64_t end =
            header.pixel_offset + padded_row(header.width, header.bits) * static_cast<std::uint64_t>(header.height);
        const std::uint64_t trailing = end < file.size() ? file.size() - end : 0;
        picture.trailing_bytes = static_cast<std::size_t>(trailing);
    }

    return picture;
}

}  // namespace

std::expected<BmpPicture, BmpError> read_bmp(std::span<const std::uint8_t> file, BmpReader reader) {
    const auto header = parse_header(file);
    if (!header) {
        return std::unexpected(header.error());
    }

    return reader == BmpReader::WINDOWS ? read_windows(file, *header) : read_wa(file, *header);
}

std::optional<std::array<std::uint8_t, BMP_PALETTE_SIZE>> remap_table(std::span<const Rgb> colour_table,
                                                                      std::span<const Rgb, BMP_PALETTE_SIZE> target) {
    if (colour_table.size() == BMP_PALETTE_SIZE && std::ranges::equal(colour_table, target)) {
        return std::nullopt;
    }

    std::array<std::uint8_t, BMP_PALETTE_SIZE> table{};

    for (std::size_t index = 0; index < std::min(colour_table.size(), BMP_PALETTE_SIZE); ++index) {
        const Rgb& source = colour_table[index];
        std::int32_t best_distance = std::numeric_limits<std::int32_t>::max();

        for (std::size_t candidate = 0; candidate < BMP_PALETTE_SIZE; ++candidate) {
            const Rgb& colour = target[candidate];
            // Separate steps, each rounded to a double (no fused multiply-add).
            const double red = std::abs(colour.red - source.red);
            const double green = std::abs(colour.green - source.green) * GREEN_WEIGHT;
            const double partial = green + red;
            const double blue = std::abs(colour.blue - source.blue) * BLUE_WEIGHT;
            const auto distance = static_cast<std::int32_t>(partial + blue);
            if (distance < best_distance) {
                best_distance = distance;
                table[index] = static_cast<std::uint8_t>(candidate);
            }
        }
    }

    return table;
}

std::expected<std::vector<std::uint8_t>, RemapError> remap_pixels(const BmpPicture& picture,
                                                                  std::span<const Rgb, BMP_PALETTE_SIZE> target) {
    const auto table = remap_table(picture.colour_table, target);
    if (!table) {
        return picture.pixels;
    }

    std::vector<std::uint8_t> pixels;
    pixels.reserve(picture.pixels.size());

    for (const std::uint8_t pixel : picture.pixels) {
        if (pixel >= picture.colour_table.size()) {
            return std::unexpected(RemapError::UNINITIALISED_COLOUR_USED);
        }

        pixels.push_back((*table)[pixel]);
    }

    return pixels;
}

}  // namespace wh::assets
