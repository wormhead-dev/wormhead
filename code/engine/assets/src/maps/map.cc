// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/maps/map.hh>

#include <byte_stream.hh>

#include <algorithm>
#include <bit>
#include <format>
#include <utility>

namespace wh::assets {

namespace {

// The FILETIMEs the game dates legacy maps by.
constexpr std::uint64_t TERRAIN_LIST_CHANGED = 0x01C23E6E89E5AB10;  // 2002-08-08
constexpr std::uint64_t FIRST_TERRAIN_LIST = 0x01BE8D959016A800;    // 1999-04-23

// The type word a map file starts with, before its header or its PNG.
constexpr std::uint32_t LTRI_OFFSET = 44;  // where the game seeks to the picture
constexpr std::uint32_t LTRI_MAGIC = 0x4952544C;  // "LTRI"
constexpr std::uint32_t LTRI_COMPRESSED_FLAG = 0x40;  // the one flag bit the check ignores
constexpr std::uint32_t LTRI_WHITE = 0xFFFFFF;

constexpr std::size_t CUS_COLOUR_COUNT = 64;
constexpr std::size_t CUS_PALETTE_BYTES = 0x100;  // B, G, R, 0 per colour
constexpr std::size_t CUS_PIXEL_BYTES = std::size_t{CLASSIC_MAP_WIDTH} * CLASSIC_MAP_HEIGHT;  // 0x146400
constexpr std::uint16_t CUS_PALETTE_COUNT = 65;

// The image landscape seed's constants: the LCG step inverted.
constexpr std::uint32_t SEED_PER_DRAW = 0x58C50000;
constexpr std::uint32_t SEED_PER_LOW_WORD = 0x11FA73B;
constexpr std::uint32_t SEED_PER_WRAP = 0x1DC00000;
constexpr std::uint32_t SEED_PER_QUOTIENT = 0x7F00000;
constexpr std::uint32_t SEED_OFFSET = 0x25D60FE5;
constexpr std::uint32_t QUOTIENTS_PER_WRAP = 36;

// oldest_map_version's steps, in the game's order.
constexpr std::uint16_t WIDE_VERSION = 256;
constexpr std::int32_t WIDE_VERSION_OLDEST = 203;
constexpr std::uint32_t MOST_WATER = 50;
constexpr std::int32_t DEEP_WATER_OLDEST = 72;
constexpr std::uint32_t TALLEST_MAP = 32600;
constexpr std::uint32_t ISLAND_HEADROOM = 2048;
constexpr std::int32_t TALL_MAP_OLDEST = 60;
constexpr std::uint16_t NEWER_VERSION = 32;
constexpr std::int32_t NEWER_VERSION_OLDEST = 58;
constexpr std::int32_t NEW_VERSION_OLDEST = 53;
constexpr std::uint32_t WIDTH_STEP = 64;
constexpr std::uint32_t HEIGHT_STEP = 232;
constexpr std::int32_t ODD_SIZE_OLDEST = 52;
constexpr std::int32_t SIZED_OLDEST = 50;
constexpr std::int32_t NEW_TERRAIN_OLDEST = 43;
constexpr std::int32_t OLD_TERRAIN = -1;
constexpr std::int32_t OLD_TERRAIN_OLDEST = -2;
constexpr std::int32_t OLDER_TERRAIN = -2;
constexpr std::int32_t OLDER_TERRAIN_OLDEST = -4;
constexpr std::uint16_t FEW_COLOURS = 97;
constexpr std::uint16_t CLASSIC_COLOURS = 65;
constexpr std::int32_t MORE_COLOURS_OLDEST = 16;
constexpr std::int32_t CLASSIC_PNG_OLDEST = 4;
constexpr std::int32_t PNG_OLDEST = 42;
constexpr std::int32_t ANY_VERSION = -1;

std::int32_t signed_word(std::uint32_t value) { return std::bit_cast<std::int32_t>(value); }

void put_u32(std::span<std::uint8_t> out, std::size_t offset, std::uint32_t value) {
    for (std::size_t index = 0; index < 4; ++index) {
        out[offset + index] = static_cast<std::uint8_t>(value >> (8 * index));
    }
}

void put_s32(std::span<std::uint8_t> out, std::size_t offset, std::int32_t value) {
    put_u32(out, offset, std::bit_cast<std::uint32_t>(value));
}

// The drawn map's picture header the game checks.
std::optional<ThmError> check_ltri_header(std::span<const std::uint8_t> file) {
    ByteStream stream(file);
    stream.seek(LTRI_OFFSET);
    const auto magic = stream.u32();
    const auto flags = stream.u32();
    const auto one = stream.u16();
    const auto width = stream.u16();
    const auto height = stream.u16();
    const auto stride_a = stream.u16();
    const auto stride_b = stream.u16();
    const auto two = stream.u16();
    const auto zero = stream.u32();
    const auto white = stream.u32();

    // The reads are in a row: with the last one there, every one is.
    if (!white) {
        return ThmError::SHORT_LTRI_HEADER;
    }

    if (magic.value() != LTRI_MAGIC) {
        return ThmError::NOT_LTRI;
    }

    if ((flags.value() & ~LTRI_COMPRESSED_FLAG) != 1 || one.value() != 1 || width.value() != CLASSIC_MAP_WIDTH ||
        height.value() != CLASSIC_MAP_HEIGHT) {
        return ThmError::LTRI_NOT_1920X696X1;
    }

    if (stride_a.value() != stride_b.value() || two.value() != 2 || zero.value() != 0 || white.value() != LTRI_WHITE) {
        return ThmError::LTRI_HEADER_MISMATCH;
    }

    return std::nullopt;
}

// The type word and the header a map file without a PNG starts with.
std::vector<std::uint8_t> thm_start(ThmType type, const MapHeader& header) {
    std::vector<std::uint8_t> file(THM_TYPE_BYTES + MAP_HEADER_BYTES);
    put_u32(file, 0, std::to_underlying(type));
    const auto bytes = write_map_header(header);
    std::ranges::copy(bytes, file.begin() + THM_TYPE_BYTES);
    return file;
}

}  // namespace

std::optional<std::string_view> terrain_name(std::uint32_t index) {
    if (index >= TERRAIN_COUNT) {
        return std::nullopt;
    }

    return terrain_names()[index];
}

TerrainRef unpack_terrain(std::uint32_t terrain_word) {
    TerrainRef terrain{.index = terrain_word & 0xFFFF,
                       .version = static_cast<std::int16_t>(static_cast<std::uint16_t>(terrain_word >> 16))};
    if (terrain.version == -1 && terrain.index == INSERTED_TERRAIN) {
        ++terrain.index;
    } else if (terrain.version == 0 && terrain.index >= INSERTED_TERRAIN) {
        ++terrain.index;
    }

    return terrain;
}

std::uint32_t pack_terrain(TerrainRef terrain) {
    std::uint32_t index = terrain.index;
    std::int32_t version = terrain.version;
    if (version >= 1) {
        if (index != INSERTED_TERRAIN) {
            version = 0;

            if (index > INSERTED_TERRAIN) {
                --index;
            }
        }
    } else if (index == INSERTED_TERRAIN) {
        version = version != 0 ? -2 : 1;
    } else if (version == -2) {
        version = -1;
    } else if (version == 0 && index > INSERTED_TERRAIN) {
        --index;
    }

    return (std::bit_cast<std::uint32_t>(version) << 16) + index;
}

TerrainRef date_legacy_terrain(std::uint32_t terrain_word, std::uint64_t last_write_time) {
    TerrainRef terrain = unpack_terrain(terrain_word);
    if (terrain.version != 0 || last_write_time >= TERRAIN_LIST_CHANGED) {
        return terrain;
    }

    // The raw word, not the unpacked index: version 0 has moved 26 to 27.
    if (last_write_time < FIRST_TERRAIN_LIST && terrain_word == INSERTED_TERRAIN) {
        return {.index = terrain.index - 1, .version = -2};
    }

    terrain.version = -1;
    return terrain;
}

MapHeader read_map_header(std::span<const std::uint8_t, MAP_HEADER_BYTES> bytes, std::uint16_t spawn_quota) {
    ByteStream stream(bytes);
    const auto next = [&stream] { return *stream.u32(); };
    MapHeader header;
    header.seed = next();
    header.object_seed = next();
    header.cavern = signed_word(next());
    header.variant = signed_word(next());
    header.no_indestructible_border = signed_word(next());
    header.objects_percent = signed_word(next());
    header.bridges_percent = signed_word(next());
    header.water_percent = signed_word(next());
    header.terrain_word = next();
    header.reserved = signed_word(next());
    header.spawn_quota = spawn_quota;
    return header;
}

std::array<std::uint8_t, MAP_HEADER_BYTES> write_map_header(const MapHeader& header) {
    std::array<std::uint8_t, MAP_HEADER_BYTES> bytes{};
    put_u32(bytes, 0x00, header.seed);
    put_u32(bytes, 0x04, header.object_seed);
    put_s32(bytes, 0x08, header.cavern);
    put_s32(bytes, 0x0C, header.variant);
    put_s32(bytes, 0x10, header.no_indestructible_border);
    put_s32(bytes, 0x14, header.objects_percent);
    put_s32(bytes, 0x18, header.bridges_percent);
    put_s32(bytes, 0x1C, header.water_percent);
    put_u32(bytes, 0x20, header.terrain_word);
    put_s32(bytes, 0x24, header.reserved);
    return bytes;
}

std::vector<std::uint8_t> write_map_chunk(const MapHeader& header) {
    const auto bytes = write_map_header(header);
    std::vector<std::uint8_t> chunk(bytes.begin(), bytes.end());

    if (header.spawn_quota == DEFAULT_SPAWN_QUOTA) {
        return chunk;
    }

    chunk.push_back(static_cast<std::uint8_t>(header.spawn_quota));

    if (header.spawn_quota > 0xFF) {
        chunk.push_back(static_cast<std::uint8_t>(header.spawn_quota >> 8));
    }

    return chunk;
}

std::optional<MapHeaderProblem> check_map_header(const MapHeader& header) {
    const TerrainRef terrain = header.terrain();

    // The version plus 2, read unsigned, is at most 3.
    if (terrain.version < -2 || terrain.version > 1) {
        return MapHeaderProblem::VERSION_OUT_OF_RANGE;
    }

    if (terrain.index >= TERRAIN_COUNT) {
        return MapHeaderProblem::TERRAIN_OUT_OF_RANGE;
    }

    if (header.spawn_quota > MAX_SPAWN_QUOTA) {
        return MapHeaderProblem::SPAWN_QUOTA_TOO_LARGE;
    }

    if (terrain.version >= 0 && header.reserved != 0) {
        return MapHeaderProblem::RESERVED_NOT_ZERO;
    }

    return std::nullopt;
}

std::expected<ThmFile, ThmFailure> read_thm(std::span<const std::uint8_t> file) {
    const auto type_word = u32_at(file, 0);
    if (!type_word) {
        return std::unexpected(ThmFailure{.error = ThmError::SHORT_TYPE});
    }

    const auto type = static_cast<ThmType>(*type_word);
    ThmFile thm;

    if (type == ThmType::PNG) {
        // Past the type, a PNG map as a match reads it.
        auto picture = read_map_png(file.subspan(4));
        if (!picture) {
            return std::unexpected(ThmFailure{.error = ThmError::PNG, .png = std::move(picture.error())});
        }

        thm.type = ThmType::PNG;
        thm.header = picture->header;
        thm.picture = std::move(*picture);
    } else {
        if (file.size() < 4 + MAP_HEADER_BYTES) {
            return std::unexpected(ThmFailure{.error = ThmError::SHORT_HEADER});
        }

        // Types 1 and 2 carry no quota: 18.
        thm.header = read_map_header(file.subspan<4, MAP_HEADER_BYTES>());

        if (type == ThmType::DRAWN) {
            if (const auto problem = check_ltri_header(file)) {
                return std::unexpected(ThmFailure{.error = *problem});
            }

            thm.type = ThmType::DRAWN;
            thm.ltri_picture.assign(file.begin() + LTRI_OFFSET, file.end());
        } else if (type == ThmType::GENERATED) {
            thm.type = ThmType::GENERATED;
        } else {
            return std::unexpected(ThmFailure{.error = ThmError::UNKNOWN_TYPE});
        }
    }

    if (const auto problem = check_map_header(thm.header)) {
        return std::unexpected(ThmFailure{.error = ThmError::INVALID_HEADER, .header_problem = *problem});
    }

    return thm;
}

std::vector<std::uint8_t> write_generated_thm(const MapHeader& header) { return thm_start(ThmType::GENERATED, header); }

std::vector<std::uint8_t> write_drawn_thm(const MapHeader& header, std::span<const std::uint8_t> ltri_picture) {
    std::vector<std::uint8_t> file = thm_start(ThmType::DRAWN, header);
    file.insert(file.end(), ltri_picture.begin(), ltri_picture.end());
    return file;
}

std::vector<std::uint8_t> write_png_thm(const MapHeader& header, const MapPngImage& image) {
    std::vector<std::uint8_t> file(THM_TYPE_BYTES);
    put_u32(file, 0, std::to_underlying(ThmType::PNG));
    const std::vector<std::uint8_t> png = write_map_png(header, image);
    file.insert(file.end(), png.begin(), png.end());
    return file;
}

std::optional<std::vector<std::uint8_t>> write_png_thm(const MapPicture& picture) {
    const auto image = write_map_png_image(picture);
    if (!image) {
        return std::nullopt;
    }
    return write_png_thm(picture.header, *image);
}

std::optional<std::span<const std::uint8_t>> thm_png(std::span<const std::uint8_t> thm) {
    if (u32_at(thm, 0) != std::to_underlying(ThmType::PNG)) {
        return std::nullopt;
    }
    return thm.subspan(THM_TYPE_BYTES);
}

std::int32_t oldest_map_version(const ThmFile& map) {
    const MapPicture* const png = map.type == ThmType::PNG && map.picture ? &*map.picture : nullptr;
    const MapHeader& header = map.header;
    const std::uint16_t version = header.spawn_quota;

    if (version >= WIDE_VERSION) {
        return WIDE_VERSION_OLDEST;
    }

    // The water is compared unsigned.
    if (static_cast<std::uint32_t>(header.water_percent) > MOST_WATER) {
        return DEEP_WATER_OLDEST;
    }

    if (png != nullptr && png->height >= TALLEST_MAP - (header.cavern != 0 ? 0 : ISLAND_HEADROOM)) {
        return TALL_MAP_OLDEST;
    }

    if (version > NEWER_VERSION) {
        return NEWER_VERSION_OLDEST;
    }

    if (version > DEFAULT_SPAWN_QUOTA) {
        return NEW_VERSION_OLDEST;
    }

    if (png != nullptr && (png->width != CLASSIC_MAP_WIDTH || png->height != CLASSIC_MAP_HEIGHT)) {
        const bool odd = png->width % WIDTH_STEP != 0 || png->height % HEIGHT_STEP != 0 ||
                         png->width < CLASSIC_MAP_WIDTH || png->height < HEIGHT_STEP;
        return odd ? ODD_SIZE_OLDEST : SIZED_OLDEST;
    }

    const std::int32_t terrain = header.terrain().version;
    if (terrain >= 1) {
        return NEW_TERRAIN_OLDEST;
    }

    if (terrain == OLD_TERRAIN) {
        return OLD_TERRAIN_OLDEST;
    }

    if (terrain == OLDER_TERRAIN) {
        return OLDER_TERRAIN_OLDEST;
    }

    if (png != nullptr && terrain == 0) {
        if (version == DEFAULT_SPAWN_QUOTA && png->palette_count <= FEW_COLOURS) {
            return png->palette_count > CLASSIC_COLOURS ? MORE_COLOURS_OLDEST : CLASSIC_PNG_OLDEST;
        }

        return PNG_OLDEST;
    }

    return ANY_VERSION;
}

std::expected<MapHeader, EditorMapError> read_lev(std::span<const std::uint8_t> file) {
    if (file.size() < MAP_HEADER_BYTES) {
        return std::unexpected(EditorMapError::SHORT_HEADER);
    }

    return read_map_header(file.first<MAP_HEADER_BYTES>());
}

std::expected<CusMap, EditorMapError> read_cus(std::span<const std::uint8_t> file) {
    if (file.size() < MAP_HEADER_BYTES) {
        return std::unexpected(EditorMapError::SHORT_HEADER);
    }

    if (file.size() < MAP_HEADER_BYTES + CUS_PALETTE_BYTES + CUS_PIXEL_BYTES) {
        return std::unexpected(EditorMapError::TRUNCATED_CUS);
    }

    CusMap map;
    map.header = read_map_header(file.first<MAP_HEADER_BYTES>(), 0);
    const auto colours = file.subspan(MAP_HEADER_BYTES, CUS_PALETTE_BYTES);

    for (std::size_t index = 0; index < CUS_COLOUR_COUNT; ++index) {
        const auto colour = colours.subspan(4 * index, 4);
        map.picture.palette[index + 1] = Rgb{.red = colour[2], .green = colour[1], .blue = colour[0]};
    }

    map.picture.width = CLASSIC_MAP_WIDTH;
    map.picture.height = CLASSIC_MAP_HEIGHT;
    map.picture.palette_count = CUS_PALETTE_COUNT;
    const auto pixels = file.subspan(MAP_HEADER_BYTES + CUS_PALETTE_BYTES, CUS_PIXEL_BYTES);
    map.picture.pixels.assign(pixels.begin(), pixels.end());
    return map;
}

std::string image_landscape_path(std::string_view data_folder, std::string_view name) {
    return std::format("{}\\Image\\{}.img", data_folder, name);
}

std::string imgholes_path(std::string_view name) { return std::format("data\\ImgHoles\\{}.bin", name); }

ImgHolesPick pick_image_map_seed(std::span<const std::uint8_t> table, std::uint32_t random) {
    // fread(buffer, 0x730, 1) returns 0 for a shorter file.
    if (table.size() < IMGHOLES_DRAWS) {
        return {.seed = random};
    }

    std::vector<std::uint16_t> good;

    for (std::size_t draw = 0; draw < IMGHOLES_DRAWS; ++draw) {
        if (table[draw] >= IMGHOLES_MIN_SPAWNS) {
            good.push_back(static_cast<std::uint16_t>(draw));
        }
    }

    if (good.empty()) {
        return {.seed = random};
    }

    // ldiv(random >> 16, count); both are non-negative.
    const std::uint32_t high = random >> 16;
    const auto count = static_cast<std::uint32_t>(good.size());
    const std::uint32_t quotient = high / count;
    const std::uint16_t draw = good[high % count];
    const std::uint32_t seed = SEED_PER_DRAW * std::uint32_t{draw} - SEED_PER_LOW_WORD * (random & 0xFFFF) -
                               SEED_PER_WRAP * (quotient / QUOTIENTS_PER_WRAP) + SEED_PER_QUOTIENT * quotient +
                               SEED_OFFSET;
    return {.seed = seed, .draw = draw};
}

}  // namespace wh::assets
