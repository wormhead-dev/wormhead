// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets::ltri. A picture that decodes has every
// pixel of its size, land or not, and has read no more than its file; written
// again, it decodes to the same pixels.
#include <wh/assets/maps/ltri_picture.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>

namespace ltri = wh::assets::ltri;

namespace {

// Where the header holds the width and, after it, the height.
constexpr std::size_t WIDTH_OFFSET = 10;
constexpr std::size_t HEIGHT_OFFSET = 12;
// A few bytes of code can draw a picture of any size: those larger than a
// drawn map's, 1920 x 696, take long and are left out.
constexpr std::size_t MOST_PIXELS = std::size_t{1920} * 696;

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

std::size_t word_at(std::span<const std::uint8_t> file, std::size_t offset) {
    return static_cast<std::size_t>(file[offset] | (file[offset + 1] << 8));
}

}  // namespace

// libFuzzer calls it; declared first for -Wmissing-prototypes.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> file(data, size);
    if (size >= ltri::HEADER_SIZE && word_at(file, WIDTH_OFFSET) * word_at(file, HEIGHT_OFFSET) > MOST_PIXELS) {
        return 0;
    }

    const auto picture = ltri::decode(file);
    if (!picture) {
        return 0;
    }

    require(picture->width == word_at(file, WIDTH_OFFSET) && picture->height == word_at(file, HEIGHT_OFFSET));
    require(picture->pixels.size() == std::size_t{picture->width} * picture->height);
    require(std::ranges::all_of(picture->pixels, [](std::uint8_t pixel) { return pixel <= 1; }));
    require(picture->stream_size <= size - ltri::HEADER_SIZE);

    const auto again = ltri::decode(ltri::encode(picture->width, picture->pixels));
    require(again && again->width == picture->width && again->height == picture->height);
    require(again->pixels == picture->pixels);

    return 0;
}
