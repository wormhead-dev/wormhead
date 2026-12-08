// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets' Map editor pictures. The input is read as
// an .img and as a .dat. A picture that reads has one byte per pixel and a
// size, a black entry 0, and a palette that covers every pixel and that a
// PNG holds.
#include <wh/assets/pictures/editor_picture.hh>
#include <wh/assets/pictures/paletted_picture.hh>
#include <wh/assets/pictures/rgb.hh>

#include <algorithm>
#include <cstddef>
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

// Small enough for the fuzzer's memory limit.
constexpr std::uint64_t FUZZ_MAX_PIXELS = 0x400000;
constexpr std::uint16_t PNG_MOST_COLOURS = 256;

void check(const assets::PalettedPicture& picture) {
    require(picture.width > 0 && picture.height > 0);
    require(picture.pixels.size() == std::uint64_t{picture.width} * picture.height);
    require(picture.palette[0] == assets::Rgb{});
    require(picture.palette_count >= 1 && picture.palette_count <= PNG_MOST_COLOURS);
    require(
        std::ranges::all_of(picture.pixels, [&picture](std::uint8_t pixel) { return pixel < picture.palette_count; }));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    if (const auto img = assets::read_editor_img(input, FUZZ_MAX_PIXELS)) {
        check(*img);
    }
    if (const auto dat = assets::read_editor_dat(input, FUZZ_MAX_PIXELS)) {
        check(*dat);
    }
    return 0;
}
