// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::read_image. Each input is read with and
// without dword alignment; a picture that reads has WA.exe's geometry, a
// consumed size inside the input, and reads the same into a fresh registry.
#include <wh/assets/pictures/image.hh>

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

void check(std::span<const std::uint8_t> input, assets::PixelAlignment alignment) {
    assets::PaletteRegistry registry(1, 254);
    const auto read = assets::read_image(input, registry, alignment);
    require(registry.added().size() <= assets::MAX_IMAGE_PALETTE);
    assets::PaletteRegistry fresh(1, 254);
    const auto again = assets::read_image(input, fresh, alignment);
    require(read.has_value() == again.has_value());

    if (!read) {
        require(again.error() == read.error());
        return;
    }

    const assets::Image& image = read->image;
    require(image.bits_per_pixel == 1 || image.bits_per_pixel == 8);
    require(image.stride % 4 == 0);
    require(image.stride * 8 >= std::size_t{image.bits_per_pixel} * image.width);
    require(image.pixels.size() == image.stride * image.height + assets::IMAGE_SLACK);
    require(read->size <= input.size());
    require(registry.added().size() <= image.palette.size());
    require(again->image.pixels == image.pixels && again->size == read->size);

    for (std::uint16_t y = 0; y < image.height && y < 4; ++y) {
        for (std::int32_t x = -1; x <= image.width && x < 64; ++x) {
            const std::uint8_t value = image.pixel(x, y);
            require(image.bits_per_pixel == 8 || value <= 1);

            if (x < 0 || x >= image.width) {
                require(value == 0);
            }
        }
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    check(input, assets::PixelAlignment::NONE);
    check(input, assets::PixelAlignment::DWORD);
    return 0;
}
