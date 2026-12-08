// SPDX-License-Identifier: GPL-3.0-or-later
// land.dat, read and written.
#include <wh/assets/maps/land.hh>

#include <byte_stream.hh>

#include <array>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace wh::assets {

namespace {

// One length-prefixed directory. WA.exe zeroes the length first, so a
// missing length byte reads as an empty directory.
std::expected<std::string, LandFailure> read_directory(ByteStream& stream) {
    const auto length = stream.u8();
    if (!length) {
        return std::string();
    }

    const auto bytes = stream.take(*length);
    if (!bytes) {
        return std::unexpected(LandFailure{.error = LandError::TRUNCATED_DIRECTORY, .image_error = std::nullopt});
    }

    std::string directory;

    for (const std::uint8_t byte : *bytes) {
        directory.push_back(static_cast<char>(byte));
    }

    return directory;
}

// A 1-bit mask, or none for any other depth, as WA.exe keeps them.
std::optional<Image> one_bit_only(Image image) {
    if (image.bits_per_pixel != 1) {
        return std::nullopt;
    }

    return image;
}

}  // namespace

std::expected<Land, LandFailure> read_land(std::span<const std::uint8_t> file, PaletteRegistry& registry) {
    const auto failure = [](LandError error, std::optional<ImageError> image_error = std::nullopt) {
        return std::unexpected(LandFailure{.error = error, .image_error = image_error});
    };
    ByteStream stream(file);
    Land land;
    for (std::uint32_t* field : {&land.magic, &land.file_length, &land.width, &land.height, &land.border,
                                 &land.water_bottom_percent, &land.theme_art_flag}) {
        const auto value = stream.u32();
        if (!value) {
            return failure(LandError::TRUNCATED_HEADER);
        }

        *field = *value;
    }

    const auto spawn_count = stream.u32();
    if (!spawn_count) {
        return failure(LandError::TRUNCATED_HEADER);
    }

    if (*spawn_count > MAX_LAND_SPAWN_POINTS) {
        return failure(LandError::TOO_MANY_SPAWN_POINTS);
    }

    for (std::uint32_t point = 0; point < *spawn_count; ++point) {
        const auto x = stream.u32();
        const auto y = stream.u32();
        if (!x || !y) {
            return failure(LandError::TRUNCATED_HEADER);
        }

        land.spawn_points.push_back({.x = static_cast<std::int32_t>(*x), .y = static_cast<std::int32_t>(*y)});
    }

    // Each picture starts where the previous one's reader stopped.
    const auto next_image = [&] {
        auto read = read_image(file.subspan(stream.position()), registry, PixelAlignment::NONE, MAX_LAND_IMAGE_BYTES);
        if (read) {
            stream.seek(stream.position() + read->size);
        }

        return read;
    };
    auto art = next_image();
    if (!art) {
        return failure(LandError::ART_UNREADABLE, art.error());
    }

    land.art = std::move(art->image);
    auto collision = next_image();
    if (!collision) {
        return failure(LandError::COLLISION_UNREADABLE, collision.error());
    }

    land.collision = one_bit_only(std::move(collision->image));
    auto mask = next_image();
    if (!mask) {
        return failure(LandError::MASK_UNREADABLE, mask.error());
    }

    land.mask = one_bit_only(std::move(mask->image));

    auto theme = read_directory(stream);
    if (!theme) {
        return std::unexpected(theme.error());
    }

    land.theme_directory = std::move(*theme);
    auto water = read_directory(stream);
    if (!water) {
        return std::unexpected(water.error());
    }

    land.water_directory = std::move(*water);
    return land;
}

namespace {

// Little-endian bytes, appended; lengths are patched in once known, as
// WA.exe's writer seeks back to fill its "!!!!" placeholders.
class FileWriter {
public:
    void u8(std::uint8_t value) { bytes_.push_back(value); }

    void u16(std::uint16_t value) {
        u8(static_cast<std::uint8_t>(value));
        u8(static_cast<std::uint8_t>(value >> 8));
    }

    void u32(std::uint32_t value) {
        u16(static_cast<std::uint16_t>(value));
        u16(static_cast<std::uint16_t>(value >> 16));
    }

    void bytes(std::span<const std::uint8_t> values) { bytes_.insert(bytes_.end(), values.begin(), values.end()); }

    void patch_u32(std::size_t offset, std::uint32_t value) {
        for (std::size_t index = 0; index < 4; ++index) {
            bytes_[offset + index] = static_cast<std::uint8_t>(value >> (8 * index));
        }
    }

    [[nodiscard]] std::size_t size() const { return bytes_.size(); }

    [[nodiscard]] std::vector<std::uint8_t> take() { return std::move(bytes_); }

private:
    std::vector<std::uint8_t> bytes_;
};

constexpr std::uint16_t PALETTE_FLAG = std::to_underlying(ImageFlag::PALETTE);
constexpr std::size_t MAX_DIRECTORY = 0xFF;

std::size_t row_bytes(const Image& picture) {
    return (static_cast<std::size_t>(picture.bits_per_pixel) * picture.width + 7) / 8;
}

bool holds_rows(const Image& picture) {
    return picture.stride >= row_bytes(picture) && picture.pixels.size() >= picture.stride * picture.height;
}

// The palette pass of the .img writer: each index the art uses gets its rank
// from 1, lowest index first, and its colour from the registry's added
// list. Nothing when an index has no colour there.
struct ArtPalette {
    std::array<std::uint8_t, 256> rank{};
    std::vector<Rgb> colours;
};

std::optional<ArtPalette> art_palette(const Image& art, const PaletteRegistry& registry) {
    std::array<bool, 256> used{};

    for (std::uint16_t y = 0; y < art.height; ++y) {
        for (const std::uint8_t index : art.row(y).first(art.width)) {
            used[index] = true;
        }
    }

    std::array<bool, 256> registered{};

    for (const std::uint8_t index : registry.added()) {
        registered[index] = true;
    }

    ArtPalette palette;

    for (std::size_t index = 1; index < used.size(); ++index) {
        if (!used[index]) {
            continue;
        }

        if (!registered[index]) {
            return std::nullopt;
        }

        palette.colours.push_back(registry.colour(static_cast<std::uint8_t>(index)));
        palette.rank[index] = static_cast<std::uint8_t>(palette.colours.size());
    }

    return palette;
}

// One .img record: "IMG\x1A", its length, the flags, the palette when there
// is one, the size and the rows, never compressed.
void write_picture(FileWriter& out, const Image& picture, const ArtPalette* palette) {
    const std::size_t start = out.size();
    out.u32(IMAGE_MAGIC);
    out.u32(0);
    out.u16(static_cast<std::uint16_t>(picture.bits_per_pixel | (palette != nullptr ? PALETTE_FLAG : 0)));

    if (palette != nullptr) {
        out.u16(static_cast<std::uint16_t>(palette->colours.size()));

        for (const Rgb& colour : palette->colours) {
            out.u8(colour.red);
            out.u8(colour.green);
            out.u8(colour.blue);
        }
    }

    out.u16(picture.width);
    out.u16(picture.height);

    for (std::uint16_t y = 0; y < picture.height; ++y) {
        if (palette == nullptr) {
            out.bytes(picture.row(y).first(row_bytes(picture)));
            continue;
        }

        for (const std::uint8_t index : picture.row(y).first(picture.width)) {
            out.u8(palette->rank[index]);
        }
    }

    out.patch_u32(start + 4, static_cast<std::uint32_t>(out.size() - start));
}

}  // namespace

std::expected<std::vector<std::uint8_t>, LandWriteError> write_land(const Land& land, const PaletteRegistry& registry) {
    if (land.art.bits_per_pixel != 8) {
        return std::unexpected(LandWriteError::ART_NOT_8_BIT);
    }

    if (!land.collision || land.collision->bits_per_pixel != 1 || !land.mask || land.mask->bits_per_pixel != 1) {
        return std::unexpected(LandWriteError::MASK_MISSING);
    }

    const Image& collision = *land.collision;
    const Image& mask = *land.mask;
    if (!holds_rows(land.art) || !holds_rows(collision) || !holds_rows(mask)) {
        return std::unexpected(LandWriteError::PICTURE_TOO_SHORT);
    }

    if (land.spawn_points.size() > MAX_LAND_SPAWN_POINTS) {
        return std::unexpected(LandWriteError::TOO_MANY_SPAWN_POINTS);
    }

    if (land.theme_directory.size() > MAX_DIRECTORY || land.water_directory.size() > MAX_DIRECTORY) {
        return std::unexpected(LandWriteError::DIRECTORY_TOO_LONG);
    }

    const auto palette = art_palette(land.art, registry);
    if (!palette) {
        return std::unexpected(LandWriteError::UNREGISTERED_COLOUR);
    }

    FileWriter out;
    out.u32(LAND_MAGIC);
    out.u32(0);
    out.u32(land.art.width);
    out.u32(land.art.height);
    out.u32(land.border);
    out.u32(land.water_bottom_percent);
    out.u32(land.theme_art_flag);
    out.u32(static_cast<std::uint32_t>(land.spawn_points.size()));

    for (const LandPoint& point : land.spawn_points) {
        out.u32(static_cast<std::uint32_t>(point.x));
        out.u32(static_cast<std::uint32_t>(point.y));
    }

    write_picture(out, land.art, &*palette);
    write_picture(out, collision, nullptr);
    write_picture(out, mask, nullptr);

    for (const std::string* directory : {&land.theme_directory, &land.water_directory}) {
        out.u8(static_cast<std::uint8_t>(directory->size()));

        for (const char character : *directory) {
            out.u8(static_cast<std::uint8_t>(character));
        }
    }

    out.patch_u32(4, static_cast<std::uint32_t>(out.size()));
    return out.take();
}

}  // namespace wh::assets
