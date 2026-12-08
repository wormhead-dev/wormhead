// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/pictures/import_picture.hh>

#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/colour_cut.hh>
#include <wh/assets/pictures/paletted_picture.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/pictures/rgb_picture.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace wh::assets {

namespace {

constexpr std::uint16_t IMPORT_PALETTE_COUNT = IMPORT_COLOURS + 1;
// Bilinear weights in 1/65536ths.
constexpr std::int64_t ONE = 0x10000;
constexpr std::int64_t HALF = ONE / 2;
constexpr int FRACTION_BITS = 16;

// Where output position `at` of `to` samples a source of `from`: its
// centre's place, in 1/65536ths, and the two pixels either side.
struct Sample {
    std::size_t low = 0;
    std::size_t high = 0;
    std::int64_t weight = 0;  // of `high`
};

Sample sample(std::size_t at, std::size_t from, std::size_t to) {
    const auto place =
        std::max<std::int64_t>(((static_cast<std::int64_t>((2 * at) + 1) * static_cast<std::int64_t>(from) * ONE) /
                                static_cast<std::int64_t>(2 * to)) -
                                   HALF,
                               0);
    const auto low = static_cast<std::size_t>(place >> FRACTION_BITS);
    return Sample{.low = std::min(low, from - 1), .high = std::min(low + 1, from - 1), .weight = place & (ONE - 1)};
}

std::uint8_t blend(std::uint8_t low, std::uint8_t high, std::int64_t weight) {
    return static_cast<std::uint8_t>(((low * (ONE - weight)) + (high * weight) + HALF) >> FRACTION_BITS);
}

Rgb blend(Rgb low, Rgb high, std::int64_t weight) {
    return Rgb{.red = blend(low.red, high.red, weight),
               .green = blend(low.green, high.green, weight),
               .blue = blend(low.blue, high.blue, weight)};
}

// `picture` stretched or shrunk to `width` x `height`, bilinear.
RgbPicture resample(const RgbPicture& picture, std::uint32_t width, std::uint32_t height) {
    RgbPicture out{.width = width, .height = height, .pixels = {}};
    out.pixels.reserve(std::size_t{width} * height);
    const std::size_t from_width = picture.width;
    const auto at = [&picture, from_width](std::size_t x, std::size_t y) {
        return picture.pixels[(y * from_width) + x];
    };
    for (std::size_t y = 0; y < height; ++y) {
        const Sample row = sample(y, picture.height, height);
        for (std::size_t x = 0; x < width; ++x) {
            const Sample column = sample(x, from_width, width);
            const Rgb top = blend(at(column.low, row.low), at(column.high, row.low), column.weight);
            const Rgb bottom = blend(at(column.low, row.high), at(column.high, row.high), column.weight);
            out.pixels.push_back(blend(top, bottom, row.weight));
        }
    }
    return out;
}

// Where one side of a picture goes on the canvas: from `from` in the
// picture, to `to` on the canvas, `length` pixels.
struct Span {
    std::size_t from = 0;
    std::size_t to = 0;
    std::size_t length = 0;
};

Span place(std::size_t size, std::size_t canvas) {
    if (size <= canvas) {
        return Span{.from = 0, .to = (canvas - size) / 2, .length = size};
    }
    return Span{.from = (size - canvas) / 2, .to = 0, .length = canvas};
}

}  // namespace

ImportSize import_size(const RgbPicture& picture) {
    if (picture.width == CLASSIC_MAP_WIDTH && picture.height == CLASSIC_MAP_HEIGHT) {
        return ImportSize::EXACT;
    }
    if (picture.width > CLASSIC_MAP_WIDTH || picture.height > CLASSIC_MAP_HEIGHT) {
        return ImportSize::LARGER;
    }
    return ImportSize::SMALLER;
}

PalettedPicture import_picture(const RgbPicture& picture, ImportFit fit) {
    PalettedPicture canvas;
    canvas.width = CLASSIC_MAP_WIDTH;
    canvas.height = CLASSIC_MAP_HEIGHT;
    canvas.pixels.assign(std::size_t{CLASSIC_MAP_WIDTH} * CLASSIC_MAP_HEIGHT, 0);
    canvas.palette_count = IMPORT_PALETTE_COUNT;
    // Nothing to place: an empty picture, or one whose pixels don't fill it.
    if (picture.width == 0 || picture.height == 0 ||
        picture.pixels.size() != std::uint64_t{picture.width} * picture.height) {
        return canvas;
    }

    const bool stretch = fit == ImportFit::STRETCH && import_size(picture) != ImportSize::EXACT;
    RgbPicture stretched;
    if (stretch) {
        stretched = resample(picture, CLASSIC_MAP_WIDTH, CLASSIC_MAP_HEIGHT);
    }
    const RgbPicture& source = stretch ? stretched : picture;
    PalettedPicture cut = cut_colours(source, ColourCutOptions{.colours = IMPORT_COLOURS, .dither = true});
    for (std::size_t at = 0; at < cut.pixels.size(); ++at) {
        if (source.pixels[at] == Rgb{}) {
            cut.pixels[at] = 0;
        }
    }
    canvas.palette = cut.palette;

    const Span across = place(source.width, CLASSIC_MAP_WIDTH);
    const Span down = place(source.height, CLASSIC_MAP_HEIGHT);
    for (std::size_t row = 0; row < down.length; ++row) {
        const auto from =
            cut.pixels.begin() + static_cast<std::ptrdiff_t>(((down.from + row) * source.width) + across.from);
        const auto to =
            canvas.pixels.begin() + static_cast<std::ptrdiff_t>(((down.to + row) * CLASSIC_MAP_WIDTH) + across.to);
        std::copy_n(from, across.length, to);
    }
    return canvas;
}

}  // namespace wh::assets
