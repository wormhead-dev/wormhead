// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets level objects. The input is read as an
// index.txt, as an .inf and as an .img; the index has at most 32 names of at
// most 31 bytes and never reads past the input; the numbers never read past
// it either; a picture that reads gives grids of wide * high cells for every
// anchor, and mirroring twice gives the picture back.
#include <wh/assets/maps/level_objects.hh>

#include <cstdint>
#include <exception>
#include <span>
#include <utility>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

constexpr std::uint8_t REGISTRY_FIRST = 1;
constexpr std::uint8_t REGISTRY_LAST = 255;
constexpr std::uint16_t MAX_SIDE = 512;  // keeps each run fast

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);

    const assets::LevelIndex index = assets::read_level_index(input);
    require(index.names.size() <= assets::MAX_LEVEL_OBJECT_NAMES);
    require(index.bytes_read <= input.size());

    for (const auto& name : index.names) {
        require(name.size() <= assets::MAX_LEVEL_OBJECT_NAME);
    }

    require(!index.more_names_ignored || index.end == assets::LevelIndexEnd::NAME_LIMIT);

    const assets::LevelObjectNumbers numbers = assets::read_level_object_numbers(input);
    require(numbers.bytes_read <= input.size());
    require(!numbers.stopped_at || *numbers.stopped_at < input.size());
    const auto info = assets::read_level_object_info(input);
    require(info.has_value() == (numbers.values[5] <= std::to_underlying(assets::ObjectAnchor::BOTTOM)));

    assets::PaletteRegistry registry(REGISTRY_FIRST, REGISTRY_LAST);
    const auto picture = assets::read_image(input, registry, assets::PixelAlignment::DWORD);
    if (!picture || picture->image.bits_per_pixel != 8 || picture->image.width > MAX_SIDE ||
        picture->image.height > MAX_SIDE) {
        return 0;
    }

    const assets::Image& image = picture->image;
    require(assets::mirror_picture(assets::mirror_picture(image)).pixels == image.pixels);

    for (const auto anchor : {assets::ObjectAnchor::LEFT, assets::ObjectAnchor::RIGHT, assets::ObjectAnchor::TOP,
                              assets::ObjectAnchor::BOTTOM}) {
        const assets::ObjectCells cells = assets::build_object_cells(image, anchor);
        const auto count = static_cast<std::size_t>(cells.wide) * static_cast<std::size_t>(cells.high);
        require(cells.coverage.size() == count && cells.fit.size() == count);
    }

    return 0;
}
