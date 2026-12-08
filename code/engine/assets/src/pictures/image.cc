// SPDX-License-Identifier: GPL-3.0-or-later
// The .img reader, with the game's picture geometry and the remap of the
// pixels through the palette's table.
#include <wh/assets/pictures/image.hh>

#include <byte_stream.hh>

#include <wh/assets/pictures/rle.hh>

#include <algorithm>

namespace wh::assets {

namespace {

constexpr std::uint16_t flag(ImageFlag value) { return std::to_underlying(value); }

ImageError image_error(rle::DecodeFailure failure) {
    switch (failure) {
    case rle::DecodeFailure::TRUNCATED:
        return ImageError::TRUNCATED_PIXELS;
    case rle::DecodeFailure::REFERENCE_BEFORE_START:
        return ImageError::PIXEL_COPY_BEFORE_START;
    default:  // rle::DecodeFailure::OUTPUT_OVERFLOW
        return ImageError::PIXELS_OVERFLOW;
    }
}

// The flags word, after the description it may turn out to start.
std::expected<std::uint16_t, ImageError> read_flags(ByteStream& stream, std::string& description) {
    const auto flags = stream.u16();
    if (!flags) {
        return std::unexpected(ImageError::TRUNCATED_HEADER);
    }

    if ((*flags & flag(ImageFlag::DESCRIPTION_MARKERS)) == 0) {
        return *flags;
    }

    // WA.exe steps back over the two bytes and reads text up to its NUL.
    stream.seek(stream.position() - 2);

    for (;;) {
        const auto character = stream.u8();
        if (!character) {
            return std::unexpected(ImageError::UNTERMINATED_DESCRIPTION);
        }

        if (*character == 0) {
            break;
        }

        description.push_back(static_cast<char>(*character));
    }

    const auto real_flags = stream.u16();
    if (!real_flags) {
        return std::unexpected(ImageError::TRUNCATED_HEADER);
    }

    return *real_flags;
}

// The palette and the table that maps file pixels to registry indices: 0
// stays 0, value v + 1 becomes colour v's index, the rest is 0.
std::expected<rle::Dictionary, ImageError> read_palette(ByteStream& stream, PaletteRegistry& registry,
                                                        std::vector<Rgb>& palette) {
    const auto count = stream.u16();
    if (!count) {
        return std::unexpected(ImageError::TRUNCATED_PALETTE);
    }

    if (*count > MAX_IMAGE_PALETTE) {
        return std::unexpected(ImageError::PALETTE_TOO_LARGE);
    }

    const auto triples = stream.take(static_cast<std::size_t>(*count) * 3);
    if (!triples) {
        return std::unexpected(ImageError::TRUNCATED_PALETTE);
    }

    rle::Dictionary dictionary{};

    for (std::size_t index = 0; index < *count; ++index) {
        const Rgb colour{(*triples)[3 * index], (*triples)[3 * index + 1], (*triples)[3 * index + 2]};
        palette.push_back(colour);
        dictionary[index + 1] = registry.index_byte(colour);
    }

    return dictionary;
}

std::size_t row_bytes(std::uint8_t bits_per_pixel, std::uint16_t width) {
    return (static_cast<std::size_t>(bits_per_pixel) * width + 7) / 8;
}

}  // namespace

std::span<const std::uint8_t> Image::row(std::uint16_t y) const {
    return std::span(pixels).subspan(static_cast<std::size_t>(y) * stride, stride);
}

std::uint8_t Image::pixel(std::int32_t x, std::int32_t y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) {
        return 0;
    }

    const auto column = static_cast<std::size_t>(x);
    const std::span<const std::uint8_t> line = row(static_cast<std::uint16_t>(y));

    if (bits_per_pixel == 1) {
        return static_cast<std::uint8_t>((line[column >> 3] >> (column & 7)) & 1);
    }

    return line[column];
}

std::expected<ImageRead, ImageError> read_image(std::span<const std::uint8_t> input, PaletteRegistry& registry,
                                                PixelAlignment alignment, std::uint64_t max_bytes) {
    ByteStream stream(input);
    const auto magic = stream.u32();
    if (!magic) {
        return std::unexpected(ImageError::TRUNCATED_HEADER);
    }

    if (*magic != IMAGE_MAGIC) {
        return std::unexpected(ImageError::BAD_MAGIC);
    }

    const auto length = stream.u32();
    if (!length) {
        return std::unexpected(ImageError::TRUNCATED_HEADER);
    }

    Image image;
    const auto flags = read_flags(stream, image.description);
    if (!flags) {
        return std::unexpected(flags.error());
    }

    image.flags = *flags;

    // Without a palette the game has no index table; only the compressed
    // path reads one, and that is refused below.
    rle::Dictionary dictionary{};

    if (image.has_palette()) {
        const auto read = read_palette(stream, registry, image.palette);
        if (!read) {
            return std::unexpected(read.error());
        }

        dictionary = *read;
    }

    const auto width = stream.u16();
    const auto height = stream.u16();
    if (!width || !height) {
        return std::unexpected(ImageError::TRUNCATED_HEADER);
    }

    image.width = *width;
    image.height = *height;
    image.bits_per_pixel = static_cast<std::uint8_t>(image.flags & flag(ImageFlag::DEPTH_MASK));

    if (image.bits_per_pixel != 1 && image.bits_per_pixel != 8) {
        return std::unexpected(ImageError::UNSUPPORTED_BIT_DEPTH);
    }

    // The game's picture geometry: rows padded to 4 bytes, 32 bytes after
    // them.
    const std::size_t row_size = row_bytes(image.bits_per_pixel, image.width);
    image.stride = (row_size + 3) & ~std::size_t{3};

    if (std::uint64_t{image.stride} * image.height > max_bytes) {
        return std::unexpected(ImageError::TOO_LARGE);
    }

    const std::size_t rows_size = image.stride * image.height;
    image.pixels.assign(rows_size + IMAGE_SLACK, 0);

    if (alignment == PixelAlignment::DWORD) {
        // WA.exe reads a byte at a time until the record offset is a
        // multiple of 4; at the end of the record that never happens.
        const std::size_t aligned = (stream.position() + 3) & ~std::size_t{3};
        if (aligned > stream.size()) {
            return std::unexpected(ImageError::TRUNCATED_HEADER);
        }

        stream.seek(aligned);
    }

    if (image.compressed()) {
        if (!image.has_palette()) {
            return std::unexpected(ImageError::COMPRESSED_WITHOUT_PALETTE);
        }

        if (*length < stream.position()) {
            return std::unexpected(ImageError::LENGTH_INSIDE_HEADER);
        }

        // The read stops at the end of the input, like the record stream's.
        const std::size_t end = std::min<std::size_t>(*length, stream.size());
        const std::size_t payload_size = end - stream.position();
        if (payload_size > MAX_COMPRESSED_PIXELS) {
            return std::unexpected(ImageError::COMPRESSED_TOO_LARGE);
        }

        const auto payload = stream.take(payload_size);
        const auto decoded = rle::decode(payload.value(), dictionary, image.pixels.size());
        if (!decoded) {
            return std::unexpected(image_error(decoded.error()));
        }

        std::ranges::copy(decoded->pixels, image.pixels.begin());
        return ImageRead{std::move(image), stream.position()};
    }

    if (image.bits_per_pixel == 8 && image.has_palette() && rows_size == 0) {
        return std::unexpected(ImageError::EMPTY_REMAPPED_IMAGE);
    }

    for (std::size_t y = 0; y < image.height; ++y) {
        stream.read_some(std::span(image.pixels).subspan(y * image.stride, row_size));
    }

    if (image.bits_per_pixel == 8 && image.has_palette()) {
        // The remap over every row, padding included (it maps
        // through entry 0, which is 0).
        for (std::uint8_t& value : std::span(image.pixels).first(rows_size)) {
            value = dictionary[value];
        }
    }

    return ImageRead{std::move(image), stream.position()};
}

}  // namespace wh::assets
