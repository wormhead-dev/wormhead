// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/pictures/colour_cut.hh>

#include <wh/assets/pictures/paletted_picture.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/pictures/rgb_picture.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

namespace wh::assets {

namespace {

constexpr std::size_t CHANNELS = 3;
constexpr std::int32_t BRIGHTEST = 255;
// Floyd-Steinberg's weights, in sixteenths: right, below left, below, below
// right.
constexpr std::int32_t SIXTEENTHS = 16;
constexpr std::int32_t RIGHT_WEIGHT = 7;
constexpr std::int32_t BELOW_LEFT_WEIGHT = 3;
constexpr std::int32_t BELOW_WEIGHT = 5;
constexpr std::int32_t BELOW_RIGHT_WEIGHT = 1;

using Channels = std::array<std::int32_t, CHANNELS>;

Channels channels_of(Rgb colour) { return {colour.red, colour.green, colour.blue}; }

bool is_black(Rgb colour) { return colour == Rgb{}; }

// One of the picture's colours and how many pixels have it.
struct Shade {
    Rgb colour;
    std::uint32_t count = 0;
};

// A colour as one number, red highest, so that numbers sort as colours do.
std::uint32_t packed(Rgb colour) {
    return (std::uint32_t{colour.red} << 16U) | (std::uint32_t{colour.green} << 8U) | colour.blue;
}

Rgb unpacked(std::uint32_t colour) {
    return Rgb{.red = static_cast<std::uint8_t>(colour >> 16U),
               .green = static_cast<std::uint8_t>(colour >> 8U),
               .blue = static_cast<std::uint8_t>(colour)};
}

// A shade while it is counted, its colour packed.
struct Counted {
    std::uint32_t colour = 0;
    std::uint32_t count = 0;
};

bool by_colour(const Counted& left, const Counted& right) { return left.colour < right.colour; }

// `counted`, sorted by colour, with each colour's counts added into one.
void add_up(std::vector<Counted>& counted) {
    std::size_t kept = 0;
    for (std::size_t at = 0; at < counted.size(); ++at) {
        if (kept != 0 && counted[kept - 1].colour == counted[at].colour) {
            counted[kept - 1].count += counted[at].count;
        } else {
            counted[kept++] = counted[at];
        }
    }
    counted.resize(kept);
}

std::vector<Shade> shades_of(const std::vector<Counted>& counted) {
    std::vector<Shade> shades;
    shades.reserve(counted.size());
    for (const Counted& shade : counted) {
        shades.push_back(Shade{.colour = unpacked(shade.colour), .count = shade.count});
    }
    return shades;
}

// The fewest pixels counted at a time.
constexpr std::size_t SLICE_PIXELS = std::size_t{1} << 16U;

// The picture's colours but black, each once, sorted as packed numbers. The
// pixels are counted a slice at a time, each slice no smaller than the
// shades found so far, so the memory grows with the shades, not the pixels.
std::vector<Shade> shades_of(const RgbPicture& picture) {
    const std::size_t pixels = picture.pixels.size();
    std::vector<Counted> counted;
    std::vector<std::uint32_t> slice;
    for (std::size_t begin = 0; begin < pixels;) {
        const std::size_t end = begin + std::min(pixels - begin, std::max(SLICE_PIXELS, counted.size()));
        slice.clear();
        for (std::size_t at = begin; at < end; ++at) {
            if (!is_black(picture.pixels[at])) {
                slice.push_back(packed(picture.pixels[at]));
            }
        }
        begin = end;
        std::ranges::sort(slice);

        const auto before = static_cast<std::ptrdiff_t>(counted.size());
        for (const std::uint32_t colour : slice) {
            counted.push_back(Counted{.colour = colour, .count = 1});
        }
        std::inplace_merge(counted.begin(), counted.begin() + before, counted.end(), by_colour);
        add_up(counted);
    }
    return shades_of(counted);
}

constexpr std::size_t PALETTE_ENTRIES = std::tuple_size_v<decltype(PalettedPicture::palette)>;

// A paletted picture's colours but black: its palette's, each counted once
// per pixel, an entry's colour taken once however many entries share it.
// Entry 0 is black.
std::vector<Shade> shades_of(const PalettedPicture& picture) {
    std::array<std::uint32_t, PALETTE_ENTRIES> uses{};
    for (const std::uint8_t pixel : picture.pixels) {
        ++uses.at(pixel);
    }
    std::vector<Counted> counted;
    for (std::size_t entry = 1; entry < PALETTE_ENTRIES; ++entry) {
        if (uses.at(entry) != 0 && !is_black(picture.palette.at(entry))) {
            counted.push_back(Counted{.colour = packed(picture.palette.at(entry)), .count = uses.at(entry)});
        }
    }
    std::ranges::sort(counted, by_colour);
    add_up(counted);
    return shades_of(counted);
}

// A box's widest channel and how wide it is.
struct Spread {
    std::size_t channel = 0;
    std::int32_t width = 0;
};

// A run of shades the cut keeps together, and its spread, found once when
// the box is made.
struct Box {
    std::size_t begin = 0;
    std::size_t end = 0;
    Spread spread;
};

Spread spread_of(std::span<const Shade> shades) {
    Channels lowest{BRIGHTEST, BRIGHTEST, BRIGHTEST};
    Channels highest{};
    for (const Shade& shade : shades) {
        const Channels value = channels_of(shade.colour);
        for (std::size_t channel = 0; channel < CHANNELS; ++channel) {
            lowest[channel] = std::min(lowest[channel], value[channel]);
            highest[channel] = std::max(highest[channel], value[channel]);
        }
    }
    Spread widest;
    for (std::size_t channel = 0; channel < CHANNELS; ++channel) {
        if (highest[channel] - lowest[channel] > widest.width) {
            widest = Spread{.channel = channel, .width = highest[channel] - lowest[channel]};
        }
    }
    return widest;
}

constexpr std::size_t CHANNEL_VALUES = 256;

// `shades` sorted by one channel, equal ones kept in their order: a counting
// sort, as a channel has only 256 values.
void sort_by(std::span<Shade> shades, std::size_t channel, std::vector<Shade>& scratch) {
    std::array<std::size_t, CHANNEL_VALUES> starts{};
    for (const Shade& shade : shades) {
        ++starts.at(static_cast<std::size_t>(channels_of(shade.colour)[channel]));
    }
    std::size_t start = 0;
    for (std::size_t& count : starts) {
        start += std::exchange(count, start);
    }
    scratch.resize(shades.size());
    for (const Shade& shade : shades) {
        scratch[starts.at(static_cast<std::size_t>(channels_of(shade.colour)[channel]))++] = shade;
    }
    std::ranges::copy(scratch, shades.begin());
}

// The median cut: the box whose colours spread widest splits across that
// channel where half its pixels lie on each side, until there are `most`
// boxes or none has two colours.
std::vector<Box> cut_boxes(std::vector<Shade>& shades, std::size_t most) {
    const auto box_of = [&shades](std::size_t begin, std::size_t end) {
        return Box{.begin = begin, .end = end, .spread = spread_of(std::span(shades).subspan(begin, end - begin))};
    };
    std::vector<Box> boxes{box_of(0, shades.size())};
    std::vector<Shade> scratch;
    while (boxes.size() < most) {
        std::size_t widest_box = boxes.size();
        Spread widest;
        for (std::size_t index = 0; index < boxes.size(); ++index) {
            if (boxes[index].spread.width > widest.width) {
                widest_box = index;
                widest = boxes[index].spread;
            }
        }
        if (widest_box == boxes.size()) {
            break;  // every box is one colour
        }

        const Box box = boxes[widest_box];
        const auto first = shades.begin() + static_cast<std::ptrdiff_t>(box.begin);
        const auto last = shades.begin() + static_cast<std::ptrdiff_t>(box.end);
        sort_by(std::span(first, last), widest.channel, scratch);

        std::uint64_t total = 0;
        for (auto shade = first; shade != last; ++shade) {
            total += shade->count;
        }
        // The first shade past half the pixels starts the second box, which
        // always keeps one shade at least, as the first does.
        std::uint64_t seen = 0;
        std::size_t split = box.begin + 1;
        for (std::size_t index = box.begin; index + 1 < box.end; ++index) {
            seen += shades[index].count;
            split = index + 1;
            if (seen * 2 >= total) {
                break;
            }
        }
        boxes[widest_box] = box_of(box.begin, split);
        boxes.push_back(box_of(split, box.end));
    }
    return boxes;
}

// A box's colour: its shades' mean, each weighted by its pixels, rounded.
Rgb mean_of(std::span<const Shade> shades) {
    std::array<std::uint64_t, CHANNELS> sums{};
    std::uint64_t total = 0;
    for (const Shade& shade : shades) {
        const Channels value = channels_of(shade.colour);
        for (std::size_t channel = 0; channel < CHANNELS; ++channel) {
            sums[channel] += static_cast<std::uint64_t>(value[channel]) * shade.count;
        }
        total += shade.count;
    }
    // Every shade has a pixel at least, so a box's total is never 0.
    const std::uint64_t pixels = std::max<std::uint64_t>(total, 1);
    const auto mean = [pixels](std::uint64_t sum) { return static_cast<std::uint8_t>((sum + (pixels / 2)) / pixels); };
    return Rgb{.red = mean(sums[0]), .green = mean(sums[1]), .blue = mean(sums[2])};
}

// The nearest of the palette's colours, black at entry 0 among them, the
// first of equals.
std::uint8_t nearest(std::span<const Rgb> palette, const Channels& value) {
    std::size_t best = 0;
    std::int32_t best_distance = std::numeric_limits<std::int32_t>::max();
    for (std::size_t entry = 0; entry < palette.size(); ++entry) {
        const Channels colour = channels_of(palette[entry]);
        std::int32_t distance = 0;
        for (std::size_t channel = 0; channel < CHANNELS; ++channel) {
            const std::int32_t difference = value[channel] - colour[channel];
            distance += difference * difference;
        }
        if (distance < best_distance) {
            best = entry;
            best_distance = distance;
        }
    }
    return static_cast<std::uint8_t>(best);
}

// `cut`, blank, filled in: its palette from `shades`, at most `most` colours
// and black, and its pixels the nearest of them to `colour_at` each pixel,
// dithered or not.
void cut_into(PalettedPicture& cut, std::vector<Shade> shades, std::size_t most, bool dither,
              const std::function<Rgb(std::size_t)>& colour_at) {
    std::size_t used = 1;
    if (!shades.empty()) {
        for (const Box& box : cut_boxes(shades, most)) {
            cut.palette[used++] = mean_of(std::span(shades).subspan(box.begin, box.end - box.begin));
        }
    }
    cut.palette_count = static_cast<std::uint16_t>(used);
    const std::span<const Rgb> palette(cut.palette.data(), used);

    // Each row's error so far, in sixteenths, for this row and the next,
    // with a column of room on each side.
    const std::size_t width = cut.width;
    const std::size_t pixels = std::size_t{cut.width} * cut.height;
    std::vector<Channels> errors(width + 2);
    std::vector<Channels> next_errors(width + 2);
    cut.pixels.resize(pixels);
    Channels last_value{-1, -1, -1};
    std::uint8_t last_entry = 0;
    for (std::size_t at = 0; at < pixels; ++at) {
        const std::size_t column = at % width;
        if (column == 0 && at != 0) {
            std::swap(errors, next_errors);
            std::ranges::fill(next_errors, Channels{});
        }
        Channels value = channels_of(colour_at(at));
        if (dither) {
            for (std::size_t channel = 0; channel < CHANNELS; ++channel) {
                value[channel] = std::clamp(value[channel] + (errors[column + 1][channel] / SIXTEENTHS), 0, BRIGHTEST);
            }
        }
        // Flat stretches repeat a value: look each new one up once.
        if (value != last_value) {
            last_value = value;
            last_entry = nearest(palette, value);
        }
        const std::uint8_t entry = last_entry;
        cut.pixels[at] = entry;
        if (!dither) {
            continue;
        }

        const Channels chosen = channels_of(palette[entry]);
        for (std::size_t channel = 0; channel < CHANNELS; ++channel) {
            const std::int32_t error = value[channel] - chosen[channel];
            errors[column + 2][channel] += error * RIGHT_WEIGHT;
            next_errors[column][channel] += error * BELOW_LEFT_WEIGHT;
            next_errors[column + 1][channel] += error * BELOW_WEIGHT;
            next_errors[column + 2][channel] += error * BELOW_RIGHT_WEIGHT;
        }
    }
}

// A cut of `width` x `height` with only black and no pixels yet.
PalettedPicture blank_cut(std::uint32_t width, std::uint32_t height) {
    PalettedPicture cut;
    cut.width = width;
    cut.height = height;
    cut.palette_count = 1;
    return cut;
}

// Whether `pixels` fill a picture's width and height: one that is short has
// no rows to dither.
bool fills(std::size_t pixels, std::uint32_t width, std::uint32_t height) {
    return pixels == std::uint64_t{width} * height;
}

}  // namespace

PalettedPicture cut_colours(const RgbPicture& picture, const ColourCutOptions& options) {
    PalettedPicture cut = blank_cut(picture.width, picture.height);
    if (fills(picture.pixels.size(), picture.width, picture.height)) {
        cut_into(cut, shades_of(picture), std::clamp<std::size_t>(options.colours, 1, MOST_CUT_COLOURS), options.dither,
                 [&picture](std::size_t at) { return picture.pixels[at]; });
    }
    return cut;
}

PalettedPicture cut_map_colours(const PalettedPicture& picture) {
    PalettedPicture cut = blank_cut(picture.width, picture.height);
    if (fills(picture.pixels.size(), picture.width, picture.height)) {
        cut_into(cut, shades_of(picture), MOST_MAP_COLOURS - 1, true, [&picture](std::size_t at) {
            const std::uint8_t pixel = picture.pixels[at];
            return pixel == 0 ? Rgb{} : picture.palette.at(pixel);
        });
    }
    cut.palette_count = MOST_MAP_COLOURS;

    const bool second_black = is_black(cut.palette[1]);
    for (std::size_t at = 0; at < cut.pixels.size(); ++at) {
        if (picture.pixels[at] == 0) {
            cut.pixels[at] = 0;
        } else if (second_black && cut.pixels[at] == 0) {
            cut.pixels[at] = 1;
        }
    }
    return cut;
}

}  // namespace wh::assets
