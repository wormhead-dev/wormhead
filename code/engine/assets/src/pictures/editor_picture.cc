// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/pictures/editor_picture.hh>

#include <byte_stream.hh>

#include <wh/assets/maps/land.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/pictures/rle.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace wh::assets {

namespace {

constexpr std::uint16_t DEPTH_MASK = std::to_underlying(ImageFlag::DEPTH_MASK);
constexpr std::uint16_t EIGHT_BITS = 8;
constexpr std::uint16_t COMPRESSED = std::to_underlying(ImageFlag::COMPRESSED);
constexpr std::uint16_t PALETTE = std::to_underlying(ImageFlag::PALETTE);
// The editor's palette is 256 entries, entry 0 black and the file's from 1.
constexpr std::uint16_t MOST_COLOURS = 255;
constexpr std::size_t ALIGNMENT = 4;
constexpr std::size_t RGB_BYTES = 3;
constexpr std::size_t MAGIC_BYTES = 4;
// What the .img table's unfilled entries hold here: past any mapped colour.
constexpr std::uint8_t UNMAPPED = 0xFF;

// .dat: the shortest file the editor reads, where the older layout's count
// sits, the art's offsets in the two layouts, and the older layout's range
// of counts.
constexpr std::size_t SHORTEST_DAT = 24;
constexpr std::size_t DAT_WIDTH_AT = 8;
constexpr std::size_t OLD_COUNT_AT = 20;
constexpr std::size_t OLD_ART_AT = 28;
constexpr std::size_t COUNT_AT = 28;
constexpr std::size_t ART_AT = 32;
constexpr std::uint32_t OLD_FEWEST_ENTRIES = 12;
constexpr std::uint32_t OLD_MOST_ENTRIES = 32;
constexpr std::size_t ENTRY_BYTES = 8;
// The art's magic and length, and the byte more the older layout skips.
constexpr std::size_t ART_FLAGS_AT = 8;
constexpr std::size_t OLD_ART_FLAGS_AT = 9;

// The .dat rle: n < 0xFF and n bytes copied; 0xFF, a distance's high and low
// bytes and a length, a copy from that far back; 0xFF 0 0 the end.
constexpr std::uint8_t DAT_COPY = 0xFF;

std::size_t aligned(std::size_t position) { return (position + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT; }

// The palette both readers give the editor: entry 0 black and the colours
// from 1, as many as `copied`, the count n + 1.
struct Colours {
    std::array<Rgb, 256> palette{};
    std::uint16_t count = 0;
};

std::expected<Colours, EditorPictureError> read_colours(ByteStream& stream, std::uint16_t copied_most) {
    const auto n = stream.u16();
    if (!n) {
        return std::unexpected(EditorPictureError::TRUNCATED_HEADER);
    }
    if (*n > MOST_COLOURS) {
        return std::unexpected(EditorPictureError::PALETTE_TOO_LARGE);
    }
    const auto bytes = stream.take(std::size_t{*n} * RGB_BYTES);
    if (!bytes) {
        return std::unexpected(EditorPictureError::TRUNCATED_HEADER);
    }

    Colours colours;
    colours.count = static_cast<std::uint16_t>(*n + 1);
    const std::uint16_t copied = std::min(*n, copied_most);
    for (std::size_t colour = 0; colour < copied; ++colour) {
        const auto rgb = bytes->subspan(RGB_BYTES * colour, RGB_BYTES);
        colours.palette[colour + 1] = Rgb{.red = rgb[0], .green = rgb[1], .blue = rgb[2]};
    }
    return colours;
}

std::expected<void, EditorPictureError> check_size(std::uint32_t width, std::uint32_t height,
                                                   std::uint64_t max_pixels) {
    if (width == 0 || height == 0) {
        return std::unexpected(EditorPictureError::EMPTY);
    }
    if (std::uint64_t{width} * height > max_pixels) {
        return std::unexpected(EditorPictureError::TOO_LARGE);
    }
    return {};
}

PalettedPicture picture_of(std::uint32_t width, std::uint32_t height, const Colours& colours,
                           std::vector<std::uint8_t>&& pixels) {
    // The highest colour index any pixel uses. The fold starts from 0 rather than from the first pixel, which GCC
    // cannot always prove is there.
    const std::uint8_t highest = std::ranges::fold_left(pixels, std::uint8_t{0}, std::ranges::max);
    return PalettedPicture{.width = width,
                           .height = height,
                           .palette = colours.palette,
                           .palette_count = std::max(colours.count, static_cast<std::uint16_t>(highest + 1)),
                           .pixels = std::move(pixels)};
}

std::expected<std::vector<std::uint8_t>, EditorPictureError> decode_dat_rle(std::span<const std::uint8_t> stream,
                                                                            std::size_t size) {
    std::vector<std::uint8_t> out;
    out.reserve(size);
    std::size_t at = 0;
    const auto failed = std::unexpected(EditorPictureError::BAD_COMPRESSION);
    for (;;) {
        if (at >= stream.size()) {
            return failed;
        }
        const std::uint8_t lead = stream[at++];
        if (lead != DAT_COPY) {
            if (stream.size() - at < lead || size - out.size() < lead) {
                return failed;
            }
            out.insert(out.end(), stream.begin() + static_cast<std::ptrdiff_t>(at),
                       stream.begin() + static_cast<std::ptrdiff_t>(at + lead));
            at += lead;
            continue;
        }

        if (stream.size() - at < 2) {
            return failed;
        }
        const std::size_t distance = (std::size_t{stream[at]} << 8) | stream[at + 1];
        at += 2;
        if (distance == 0) {
            if (out.size() != size) {
                return failed;
            }
            return out;
        }
        if (at >= stream.size()) {
            return failed;
        }
        const std::size_t length = stream[at++];
        if (distance > out.size() || size - out.size() < length) {
            return failed;
        }
        // A byte at a time, so a copy may repeat its own output.
        for (std::size_t copied = 0; copied < length; ++copied) {
            out.push_back(out[out.size() - distance]);
        }
    }
}

}  // namespace

std::expected<PalettedPicture, EditorPictureError> read_editor_img(std::span<const std::uint8_t> file,
                                                                   std::uint64_t max_pixels) {
    ByteStream stream(file);
    const auto magic = stream.u32();
    if (!magic) {
        return std::unexpected(EditorPictureError::TRUNCATED_HEADER);
    }
    if (*magic != IMAGE_MAGIC) {
        return std::unexpected(EditorPictureError::BAD_MAGIC);
    }
    const auto length = stream.u32();
    const auto flags = stream.u16();
    if (!length || !flags) {
        return std::unexpected(EditorPictureError::TRUNCATED_HEADER);
    }
    // The flags' high bits, the game's description markers among them, are
    // read past.
    if ((*flags & DEPTH_MASK) != EIGHT_BITS) {
        return std::unexpected(EditorPictureError::UNSUPPORTED_BIT_DEPTH);
    }
    // Without a palette WA.exe keeps the last map's colours, and decodes
    // through a table it never filled.
    if ((*flags & PALETTE) == 0) {
        return std::unexpected(EditorPictureError::NO_PALETTE);
    }
    const auto colours = read_colours(stream, EDITOR_IMG_COLOURS);
    if (!colours) {
        return std::unexpected(colours.error());
    }
    const auto width = stream.u16();
    const auto height = stream.u16();
    if (!width || !height) {
        return std::unexpected(EditorPictureError::TRUNCATED_HEADER);
    }
    if (const auto sized = check_size(*width, *height, max_pixels); !sized) {
        return std::unexpected(sized.error());
    }
    stream.seek(aligned(stream.position()));

    const std::size_t size = std::size_t{*width} * *height;
    std::vector<std::uint8_t> pixels(size);
    if ((*flags & COMPRESSED) != 0) {
        // The stream runs to the length, which nothing checks against the file.
        const std::size_t end = std::clamp(std::size_t{*length}, stream.position(), file.size());
        rle::Dictionary table{};
        const auto mapped = static_cast<std::uint16_t>(std::min(colours->count - 1, int{EDITOR_IMG_COLOURS}));
        for (std::size_t index = 0; index <= mapped; ++index) {
            table[index] = static_cast<std::uint8_t>(index);
        }
        // The game leaves the other entries unset: mark them.
        std::fill(table.begin() + mapped + 1, table.end(), UNMAPPED);
        auto decoded = rle::decode(file.subspan(stream.position(), end - stream.position()), table, size);
        if (!decoded) {
            return std::unexpected(EditorPictureError::BAD_COMPRESSION);
        }
        if (std::ranges::any_of(decoded->pixels, [mapped](std::uint8_t pixel) { return pixel > mapped; })) {
            return std::unexpected(EditorPictureError::UNMAPPED_COLOUR);
        }
        std::ranges::copy(decoded->pixels, pixels.begin());
    } else {
        // Rows of width bytes go to a stride of the width rounded up to 4 in
        // a buffer of width x height: past it when the width isn't.
        if (*width % ALIGNMENT != 0) {
            return std::unexpected(EditorPictureError::UNALIGNED_WIDTH);
        }
        stream.read_some(pixels);
    }

    return picture_of(*width, *height, *colours, std::move(pixels));
}

std::expected<PalettedPicture, EditorPictureError> read_editor_dat(std::span<const std::uint8_t> file,
                                                                   std::uint64_t max_pixels) {
    if (file.size() < SHORTEST_DAT) {
        return std::unexpected(EditorPictureError::TRUNCATED_HEADER);
    }
    ByteStream stream(file);
    const std::uint32_t magic = stream.u32().value();
    if (magic != LAND_MAGIC && magic != LAND_RLE_MAGIC) {
        return std::unexpected(EditorPictureError::BAD_MAGIC);
    }
    stream.seek(DAT_WIDTH_AT);
    const std::uint32_t width = stream.u32().value();
    const std::uint32_t height = stream.u32().value();

    // The older layout: a count of 12 to 32 at +20, and the art where it
    // would then start.
    std::optional<std::size_t> art_at;
    std::size_t flags_at = ART_FLAGS_AT;
    if (magic == LAND_MAGIC) {
        stream.seek(OLD_COUNT_AT);
        const std::uint32_t count = stream.u32().value();
        const std::size_t at = OLD_ART_AT + ENTRY_BYTES * std::min(count, OLD_MOST_ENTRIES);
        if (count >= OLD_FEWEST_ENTRIES && count <= OLD_MOST_ENTRIES && at + MAGIC_BYTES <= file.size()) {
            stream.seek(at);
            if (stream.u32().value() == IMAGE_MAGIC) {
                art_at = at;
                flags_at = OLD_ART_FLAGS_AT;
            }
        }
    }
    if (!art_at) {
        stream.seek(COUNT_AT);
        const auto count = stream.u32();
        if (!count) {
            return std::unexpected(EditorPictureError::TRUNCATED_HEADER);
        }
        // In 64 bits: a count near 2^32 is past any file, and past a 32-bit size_t.
        const std::uint64_t at = ART_AT + ENTRY_BYTES * std::uint64_t{*count};
        if (at + MAGIC_BYTES > file.size()) {
            return std::unexpected(EditorPictureError::MISSING_ART);
        }
        art_at = static_cast<std::size_t>(at);
    }

    stream.seek(*art_at);
    if (stream.u32() != IMAGE_MAGIC) {
        return std::unexpected(EditorPictureError::MISSING_ART);
    }
    stream.seek(*art_at + flags_at);
    const auto flags = stream.u16();
    if (!flags) {
        return std::unexpected(EditorPictureError::TRUNCATED_HEADER);
    }
    // Without a palette WA.exe gives the picture a count of 2, whose colours
    // aren't known.
    if ((*flags & PALETTE) == 0) {
        return std::unexpected(EditorPictureError::NO_PALETTE);
    }
    const auto colours = read_colours(stream, MOST_COLOURS);
    if (!colours) {
        return std::unexpected(colours.error());
    }
    const auto art_width = stream.u16();
    const auto art_height = stream.u16();
    if (!art_width || !art_height) {
        return std::unexpected(EditorPictureError::TRUNCATED_HEADER);
    }
    if (*art_width != width || *art_height != height) {
        return std::unexpected(EditorPictureError::SIZE_MISMATCH);
    }
    if (const auto sized = check_size(width, height, max_pixels); !sized) {
        return std::unexpected(sized.error());
    }

    const std::size_t size = std::size_t{width} * height;
    if (magic == LAND_MAGIC) {
        const auto pixels = stream.take(size);
        if (!pixels) {
            return std::unexpected(EditorPictureError::TRUNCATED_PIXELS);
        }
        return picture_of(width, height, *colours, std::vector<std::uint8_t>(pixels->begin(), pixels->end()));
    }

    if ((*flags & COMPRESSED) == 0) {
        return std::unexpected(EditorPictureError::UNCOMPRESSED_RLE_LAND);
    }
    const std::size_t start = std::min(aligned(stream.position()), file.size());
    auto pixels = decode_dat_rle(file.subspan(start), size);
    if (!pixels) {
        return std::unexpected(pixels.error());
    }
    return picture_of(width, height, *colours, std::move(*pixels));
}

}  // namespace wh::assets
