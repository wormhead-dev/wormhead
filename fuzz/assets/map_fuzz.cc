// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets map files. The input is read as a PNG map in
// both modes, as a .thm and its PNG, a .lev and a .cus, as the header bytes of
// a map, and as an ImgHoles table. A picture that reads has the sizes the
// game's map PNG reader allows and one byte per pixel; the editor's colours
// stay inside its palette; every failure but this library's own has an original
// result; the terrain word round-trips for every terrain.
#include <wh/assets/maps/map.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

// Small enough for the fuzzer's memory limit, big enough for any picture a
// short input decodes to.
constexpr std::uint64_t FUZZ_MAX_PIXELS = 0x400000;

void check_picture(const assets::MapPicture& picture, assets::MapReadMode mode) {
    require(picture.width >= 640 && picture.height >= 32);
    require(picture.width % 8 == 0 && picture.height % 8 == 0);
    require(picture.pixels.size() == std::uint64_t{picture.width} * picture.height);

    if (mode == assets::MapReadMode::MATCH) {
        require(picture.chunk.has_value());
        require(picture.header.spawn_quota <= assets::MAX_SPAWN_QUOTA);
        require(picture.palette[0] == assets::Rgb{});
        require(picture.palette_count <= 113);
        return;
    }

    require(picture.palette[0] == assets::Rgb{});
    require(
        std::ranges::all_of(picture.pixels, [&picture](std::uint8_t pixel) { return pixel < picture.palette_count; }));
}

void check_failure(const assets::MapPngFailure& failure, assets::MapReadMode mode) {
    const bool own =
        failure.error == assets::MapPngError::TOO_LARGE || failure.error == assets::MapPngError::TRNS_WITHOUT_PALETTE;
    require(assets::original_result(failure, mode).has_value() != own);
    require((failure.error == assets::MapPngError::PNG_ERROR) == !failure.png_message.empty());
}

void read_png(std::span<const std::uint8_t> input, assets::MapReadMode mode) {
    const assets::MapPngOptions options{.mode = mode,
                                        .rand_state = 7,
                                        .large_map_area = std::uint64_t{0x10000},
                                        .accept_large_map = input.size() % 2 == 0,
                                        .use_black_as_transparent = input.size() % 3 == 0,
                                        .max_pixels = FUZZ_MAX_PIXELS};
    const auto picture = assets::read_map_png(input, options);
    if (picture) {
        check_picture(*picture, mode);
    } else {
        check_failure(picture.error(), mode);
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    read_png(input, assets::MapReadMode::MATCH);
    read_png(input, assets::MapReadMode::EDITOR);

    if (const auto thm = assets::read_thm(input)) {
        require(!assets::check_map_header(thm->header));
        require(thm->picture.has_value() == (thm->type == assets::ThmType::PNG));
        require(assets::thm_png(input).has_value() == (thm->type == assets::ThmType::PNG));
    }

    if (const auto png = assets::thm_png(input)) {
        require(png->size() + assets::THM_TYPE_BYTES == input.size());
    }

    if (const auto header = assets::read_lev(input)) {
        require(header->spawn_quota == assets::DEFAULT_SPAWN_QUOTA);
        const auto chunk = assets::write_map_chunk(*header);
        require(chunk.size() == assets::MAP_HEADER_BYTES);
        require(std::ranges::equal(std::span(chunk), input.first(assets::MAP_HEADER_BYTES)));
        const auto terrain = header->terrain();
        if (terrain.index < assets::TERRAIN_COUNT && terrain.version >= -2 && terrain.version <= 1) {
            require(assets::unpack_terrain(assets::pack_terrain({terrain.index, 1})).index == terrain.index);
        }

        static_cast<void>(assets::date_legacy_terrain(header->terrain_word, input.size()));
    }

    if (const auto cus = assets::read_cus(input)) {
        require(cus->picture.width == assets::CLASSIC_MAP_WIDTH && cus->picture.height == assets::CLASSIC_MAP_HEIGHT);
        require(cus->picture.pixels.size() == std::size_t{assets::CLASSIC_MAP_WIDTH} * assets::CLASSIC_MAP_HEIGHT);
    }

    std::uint32_t random = 0;

    for (std::size_t index = 0; index < std::min<std::size_t>(size, 4); ++index) {
        random |= std::uint32_t{data[index]} << (8 * index);
    }

    const auto pick = assets::pick_image_map_seed(input, random);
    if (pick.draw) {
        require(input[*pick.draw] >= assets::IMGHOLES_MIN_SPAWNS);
        const std::uint32_t state = pick.seed * 1664525U + 1013904223U;
        require((state & 0xFFFF) == (random & 0xFFFF));
    } else {
        require(pick.seed == random);
    }

    return 0;
}
