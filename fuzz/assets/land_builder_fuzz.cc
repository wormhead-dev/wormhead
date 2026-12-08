// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets' land.dat builder and writer. The first
// byte picks the mode:
//   even  the rest after three control bytes (spawn quota, the spawn limit
//         gate and the quota raise, the water cap) is a PNG map read in a
//         match; a map that reads and builds gives a land.dat that reads back
//         with the map's size, at most max(limit, quota) spawn points and the
//         recorded quota, and builds to the same bytes again;
//   odd   the rest is a land.dat; one that reads and writes reads back to the
//         same spawn points and directories and writes to the same bytes.
// The theme archive is a small Level.dir made here, with soil, grass and
// the three bridge pictures.
#include <wh/assets/dir_archive.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/palette_registry.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

constexpr std::uint64_t MAX_MAP_PIXELS = 0x40000;  // keeps each run fast
constexpr std::uint8_t REGISTRY_FIRST = 1;
constexpr std::uint8_t REGISTRY_LAST = 255;

class Bytes {
public:
    Bytes& u8(std::uint8_t value) {
        bytes_.push_back(value);
        return *this;
    }

    Bytes& u16(std::uint16_t value) {
        return u8(static_cast<std::uint8_t>(value)).u8(static_cast<std::uint8_t>(value >> 8));
    }

    Bytes& u32(std::uint32_t value) {
        return u16(static_cast<std::uint16_t>(value)).u16(static_cast<std::uint16_t>(value >> 16));
    }

    Bytes& align4() {
        while (bytes_.size() % 4 != 0) {
            u8(0);
        }

        return *this;
    }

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

// An 8-bit picture of one colour (pixel (128, 0) the second, when wide enough).
std::vector<std::uint8_t> picture(std::uint16_t width, std::uint16_t height, assets::Rgb colour, assets::Rgb second) {
    Bytes image;
    image.u32(assets::IMAGE_MAGIC).u32(0).u16(0x8008).u16(2);

    for (const assets::Rgb& entry : {colour, second}) {
        image.u8(entry.red).u8(entry.green).u8(entry.blue);
    }

    image.u16(width).u16(height).align4();

    for (std::uint16_t y = 0; y < height; ++y) {
        for (std::uint16_t x = 0; x < width; ++x) {
            image.u8(x == 128 && y == 0 ? 2 : 1);
        }
    }

    std::vector<std::uint8_t> bytes = image.take();
    const auto length = static_cast<std::uint32_t>(bytes.size());

    for (std::size_t index = 0; index < 4; ++index) {
        bytes[4 + index] = static_cast<std::uint8_t>(length >> (8 * index));
    }

    return bytes;
}

// A .dir with the records in one bucket chain each, as the format lays them
// out.
assets::DirArchive level_archive() {
    const std::vector<std::pair<std::string, std::vector<std::uint8_t>>> records{
        {"soil.img", picture(4, 4, {120, 80, 40}, {1, 1, 1})},
        {"grass.img", picture(136, 4, {40, 200, 60}, {200, 200, 210})},
        {"bridge-l.img", picture(8, 8, {150, 100, 100}, {2, 2, 2})},
        {"bridge.img", picture(64, 8, {200, 200, 210}, {3, 3, 3})},
        {"bridge-r.img", picture(8, 8, {150, 100, 100}, {4, 4, 4})},
    };
    constexpr std::size_t BUCKETS = assets::DIR_BUCKET_COUNT;
    Bytes file;
    file.u32(assets::DIR_MAGIC).u32(0).u32(0);
    std::vector<std::uint32_t> offsets;

    for (const auto& [name, record] : records) {
        offsets.push_back(static_cast<std::uint32_t>(file.size()));

        for (const std::uint8_t byte : record) {
            file.u8(byte);
        }

        file.align4();
    }

    const auto table = static_cast<std::uint32_t>(file.size());
    std::vector<std::uint32_t> heads(BUCKETS, 0);
    std::vector<std::uint32_t> nexts(records.size(), 0);
    std::vector<std::uint32_t> links;
    std::uint32_t position = 4 + BUCKETS * 4;

    for (const auto& [name, record] : records) {
        links.push_back(position);
        position += static_cast<std::uint32_t>(12 + name.size() + 1);
    }

    for (std::size_t index = records.size(); index-- > 0;) {
        const std::uint16_t bucket = assets::dir_name_hash(records[index].first);
        nexts[index] = heads[bucket];
        heads[bucket] = links[index];
    }

    file.u32(0);

    for (const std::uint32_t head : heads) {
        file.u32(head);
    }

    for (std::size_t index = 0; index < records.size(); ++index) {
        file.u32(nexts[index]).u32(offsets[index]).u32(static_cast<std::uint32_t>(records[index].second.size()));

        for (const char character : records[index].first) {
            file.u8(static_cast<std::uint8_t>(character));
        }

        file.u8(0);
    }

    file.patch_u32(4, static_cast<std::uint32_t>(file.size()));
    file.patch_u32(8, table);
    auto archive = assets::DirArchive::open(file.take());
    require(archive.has_value());
    return std::move(*archive);
}

void check_map(std::span<const std::uint8_t> input) {
    if (input.size() < 3) {
        return;
    }

    const assets::MapPngOptions options{.mode = assets::MapReadMode::MATCH, .max_pixels = MAX_MAP_PIXELS};
    auto picture = assets::read_map_png(input.subspan(3), options);
    if (!picture) {
        return;
    }

    assets::ThmFile map;
    map.type = assets::ThmType::PNG;
    map.header = picture->header;
    map.header.spawn_quota = static_cast<std::uint16_t>(input[0] % 40);
    map.picture = std::move(*picture);
    assets::LandLimits limits;
    limits.spawn_limit = (input[1] & 1) != 0 ? 300 : 32;
    limits.quota_raises_spawn_limit = (input[1] & 2) != 0;

    if ((input[2] & 1) != 0) {
        limits.water_percent_cap = 50;
    }

    static const assets::DirArchive LEVEL = level_archive();
    const auto file = assets::build_land_file(map, limits, {.level = LEVEL});
    if (!file) {
        return;
    }

    assets::PaletteRegistry registry(REGISTRY_FIRST, REGISTRY_LAST);
    const auto land = assets::read_land(*file, registry);
    require(land.has_value());
    require(land->width == map.picture->width && land->height == map.picture->height);
    const auto limit = static_cast<std::size_t>(assets::island_spawn_limit(limits, map.header.spawn_quota));
    require(land->spawn_points.size() <= std::max<std::size_t>(limit, map.header.spawn_quota));
    require(land->theme_art_flag == map.header.spawn_quota);
    require(std::ranges::is_sorted(land->spawn_points, {}, &assets::LandPoint::x));
    require(assets::build_land_file(map, limits, {.level = LEVEL}) == file);
}

void check_land(std::span<const std::uint8_t> input) {
    assets::PaletteRegistry registry(REGISTRY_FIRST, REGISTRY_LAST);
    const auto land = assets::read_land(input, registry);
    if (!land) {
        return;
    }

    const auto written = assets::write_land(*land, registry);
    if (!written) {
        return;
    }

    assets::PaletteRegistry fresh(REGISTRY_FIRST, REGISTRY_LAST);
    const auto again = assets::read_land(*written, fresh);
    require(again.has_value());
    require(again->spawn_points == land->spawn_points && again->theme_directory == land->theme_directory &&
            again->water_directory == land->water_directory);
    require(assets::write_land(*again, fresh) == written);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    if (input.empty()) {
        return 0;
    }

    if (input[0] % 2 == 0) {
        check_map(input.subspan(1));
    } else {
        check_land(input.subspan(1));
    }

    return 0;
}
