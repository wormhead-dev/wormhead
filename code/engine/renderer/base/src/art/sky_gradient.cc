// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/art/sky_gradient.hh>

#include <art/archive_picture.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <utility>

namespace wh::renderer {

namespace {

// The landscape's bank: 112 indices.
constexpr std::ptrdiff_t BANK_SLOTS = 0x70;
// The fast path: at most 96 of them used, and the stock map height.
constexpr std::size_t FAST_PATH_MOST_USED = 0x60;

constexpr std::size_t SEGMENT_COUNT = SKY_STOP_COUNT - 1;
// Each stop is the mean of an 8 by 2 box: the sum of 16 bytes shifted left by
// 4 is that mean in 8.8.
constexpr std::int32_t STOP_BOX_WIDTH = 8;
constexpr std::int32_t STOP_BOX_SHIFT = 4;
constexpr std::uint32_t STOP_ROWS_SHORT = 2;  // the box's second row stays inside the key
constexpr std::int32_t CHANNEL_MAX = 0xFF00;
constexpr std::int32_t CHANNEL_SHIFT = 8;
// The distance's weights for red, green and blue.
constexpr std::array<std::int32_t, 3> CHANNEL_WEIGHTS{3, 5, 2};

// The dither's queue of the last errors along the curve, weighted 1 (the
// oldest) to 64 (the last) and divided by a flat 256.
constexpr std::size_t ERROR_QUEUE_LENGTH = 64;
constexpr std::int64_t ERROR_DIVISOR = 256;

using Channels = std::array<std::int32_t, 3>;

Channels channels(Colour48 colour) { return {colour.red, colour.green, colour.blue}; }

Channels channels(assets::Rgb colour) {
    return {colour.red << CHANNEL_SHIFT, colour.green << CHANNEL_SHIFT, colour.blue << CHANNEL_SHIFT};
}

Colour48 widened(assets::Rgb colour) {
    return {.red = static_cast<std::uint16_t>(colour.red << CHANNEL_SHIFT),
            .green = static_cast<std::uint16_t>(colour.green << CHANNEL_SHIFT),
            .blue = static_cast<std::uint16_t>(colour.blue << CHANNEL_SHIFT)};
}

std::uint16_t clamp_channel(std::int64_t value) {
    return static_cast<std::uint16_t>(std::clamp<std::int64_t>(value, 0, CHANNEL_MAX));
}

// The colour `registry` holds at `index`, or nothing outside its range or
// before it is used.
std::optional<assets::Rgb> held_colour(const assets::PaletteRegistry& registry, std::int32_t index) {
    if (index < registry.first_index() || index > registry.last_index() ||
        !registry.in_use(static_cast<std::uint8_t>(index))) {
        return std::nullopt;
    }

    return registry.colour(static_cast<std::uint8_t>(index));
}

// The Hilbert curve and its steps: each step emits the cell it leaves and moves
// on.
class SkyDither {
public:
    SkyDither(std::span<const Colour48> rows, const assets::PaletteRegistry& bank, assets::Image& picture)
        : rows_(rows)
        , bank_(bank)
        , picture_(picture) {}

    void run() {
        const std::int32_t height = picture_.height;
        // Square tiles as large as the picture allows, one under the other;
        // the last may run past the bottom.
        const std::int32_t tile = std::min<std::int32_t>(picture_.width, height);
        const std::int32_t order = std::bit_width(static_cast<std::uint32_t>(tile - 1));
        for (std::int32_t top = 0; top < height; top += tile) {
            x_ = 0;
            y_ = top;

            if (order > 0) {
                walk(order, Shape::DOWN_FIRST);
            }

            // The cell the curve stops on, which no step leaves: its tile's
            // top-right corner, inside the picture.
            emit();
        }
    }

private:
    enum class Move : std::uint8_t {
        UP,
        LEFT,
        DOWN,
        RIGHT
    };
    // A sub-curve, named by its first move.
    enum class Shape : std::uint8_t {
        DOWN_FIRST,
        RIGHT_FIRST,
        UP_FIRST,
        LEFT_FIRST
    };

    // A curve of one order: three sub-curves of the order below with a move
    // after each, then a fourth (`then`); at order 1, the three moves alone.
    struct Turn {
        std::array<Shape, 3> parts;
        std::array<Move, 3> moves;
        Shape then;
    };

    static constexpr std::array<Turn, 4> TURNS{{
        {{Shape::RIGHT_FIRST, Shape::DOWN_FIRST, Shape::DOWN_FIRST},
         {Move::DOWN, Move::RIGHT, Move::UP},
         Shape::LEFT_FIRST},
        {{Shape::DOWN_FIRST, Shape::RIGHT_FIRST, Shape::RIGHT_FIRST},
         {Move::RIGHT, Move::DOWN, Move::LEFT},
         Shape::UP_FIRST},
        {{Shape::LEFT_FIRST, Shape::UP_FIRST, Shape::UP_FIRST}, {Move::UP, Move::LEFT, Move::DOWN}, Shape::RIGHT_FIRST},
        {{Shape::UP_FIRST, Shape::LEFT_FIRST, Shape::LEFT_FIRST},
         {Move::LEFT, Move::UP, Move::RIGHT},
         Shape::DOWN_FIRST},
    }};

    // The fourth sub-curve is the loop's next pass.
    void walk(std::int32_t order, Shape shape) {
        for (; order != 1; --order) {
            const Turn& turn = TURNS.at(std::to_underlying(shape));
            for (std::size_t part = 0; part < turn.parts.size(); ++part) {
                walk(order - 1, turn.parts.at(part));
                step(turn.moves.at(part));
            }

            shape = turn.then;
        }

        for (const Move move : TURNS.at(std::to_underlying(shape)).moves) {
            step(move);
        }
    }

    // Each move's step across and down, by Move.
    struct Delta {
        std::int32_t across;
        std::int32_t down;
    };

    static constexpr std::array<Delta, 4> DELTAS{
        {{.across = 0, .down = -1}, {.across = -1, .down = 0}, {.across = 0, .down = 1}, {.across = 1, .down = 0}}};

    void step(Move move) {
        if (inside()) {
            emit();
        }

        const Delta delta = DELTAS.at(std::to_underlying(move));
        x_ += delta.across;
        y_ += delta.down;
    }

    // A curve that starts at its tile's top-left corner stays in the tile's
    // square, the next power of two up from the tile, which the picture's
    // width holds; only the bottom is passed, below a short picture or by the
    // last tile.
    static_assert(std::has_single_bit(SKY_RAMP_WIDTH));

    [[nodiscard]] bool inside() const { return y_ < picture_.height; }

    void emit() {
        const Colour48 ideal = rows_[static_cast<std::size_t>(y_)];
        const Channels wanted = channels(ideal);
        Channels bent{};
        for (std::size_t channel = 0; channel < bent.size(); ++channel) {
            std::int64_t sum = 0;

            for (std::size_t k = 0; k < ERROR_QUEUE_LENGTH; ++k) {
                sum += static_cast<std::int64_t>(errors_.at(k).at(channel)) * static_cast<std::int64_t>(k + 1);
            }

            bent.at(channel) = clamp_channel(sum / ERROR_DIVISOR + wanted.at(channel));
        }

        const std::uint8_t index = nearest_index(bank_, {.red = static_cast<std::uint16_t>(bent[0]),
                                                         .green = static_cast<std::uint16_t>(bent[1]),
                                                         .blue = static_cast<std::uint16_t>(bent[2])});
        picture_.pixels[(static_cast<std::size_t>(y_) * picture_.stride) + static_cast<std::size_t>(x_)] = index;
        // WA.exe differences against a stale slot when the index holds no
        // colour, which only a bank with no colours reaches; black here.
        const Channels emitted = channels(held_colour(bank_, index).value_or(assets::Rgb{}));
        std::ranges::rotate(errors_, errors_.begin() + 1);

        for (std::size_t channel = 0; channel < emitted.size(); ++channel) {
            errors_.back().at(channel) = wanted.at(channel) - emitted.at(channel);
        }
    }

    std::span<const Colour48> rows_;
    const assets::PaletteRegistry& bank_;
    assets::Image& picture_;
    std::int32_t x_ = 0;
    std::int32_t y_ = 0;
    std::array<Channels, ERROR_QUEUE_LENGTH> errors_{};
};

}  // namespace

std::uint8_t nearest_index(const assets::PaletteRegistry& bank, Colour48 colour) {
    const Channels wanted = channels(colour);
    std::uint8_t best = 0;
    std::int32_t best_distance = std::numeric_limits<std::int32_t>::max();

    for (const std::uint8_t index : bank.added()) {
        if (index == 0) {
            continue;
        }

        const Channels held = channels(bank.colour(index));
        std::int32_t distance = 0;
        for (std::size_t channel = 0; channel < held.size(); ++channel) {
            distance += CHANNEL_WEIGHTS.at(channel) * std::abs(held.at(channel) - wanted.at(channel));
        }

        if (distance == 0) {
            return index;
        }

        if (distance < best_distance) {
            best_distance = distance;
            best = index;
        }
    }

    return best;
}

SkyStops sample_sky_stops(const assets::Image& gradient, const assets::PaletteRegistry& colours) {
    SkyStops stops{};
    // Unsigned, as WA.exe: a key under two rows wraps and samples nothing.
    const std::uint32_t span = static_cast<std::uint32_t>(gradient.height) - STOP_ROWS_SHORT;
    std::uint32_t along = 0;
    Channels last{};

    for (Colour48& stop : stops) {
        const auto row = static_cast<std::int32_t>(along / SEGMENT_COUNT);
        Channels sum{};
        for (std::int32_t y = row; y <= row + 1; ++y) {
            for (std::int32_t x = 0; x < STOP_BOX_WIDTH; ++x) {
                if (const auto held = held_colour(colours, gradient.pixel(x, y))) {
                    last = {held->red, held->green, held->blue};
                }

                for (std::size_t channel = 0; channel < sum.size(); ++channel) {
                    sum.at(channel) += last.at(channel);
                }
            }
        }

        stop = {.red = static_cast<std::uint16_t>(sum[0] << STOP_BOX_SHIFT),
                .green = static_cast<std::uint16_t>(sum[1] << STOP_BOX_SHIFT),
                .blue = static_cast<std::uint16_t>(sum[2] << STOP_BOX_SHIFT)};
        along += span;
    }

    return stops;
}

std::vector<Colour48> sky_ramp(const SkyStops& stops, std::int32_t height) {
    std::vector<Colour48> rows;
    const std::int32_t segments = SEGMENT_COUNT;
    const std::int32_t step = height / segments;
    if (step == 0) {
        return rows;
    }

    // 6y / height is below 6 for every row, so WA.exe's branch for the last
    // stop never runs. A row's distance into its segment may pass `step`,
    // which the clamp catches.
    for (std::int32_t y = 0; y < height; ++y) {
        const std::int32_t segment = (y * segments) / height;
        const std::int32_t into = y - (segment * step);
        const Channels from = channels(stops.at(static_cast<std::size_t>(segment)));
        const Channels to = channels(stops.at(static_cast<std::size_t>(segment) + 1));
        Channels row{};
        for (std::size_t channel = 0; channel < row.size(); ++channel) {
            row.at(channel) = clamp_channel(from.at(channel) + ((to.at(channel) - from.at(channel)) * into / step));
        }

        rows.push_back({.red = static_cast<std::uint16_t>(row[0]),
                        .green = static_cast<std::uint16_t>(row[1]),
                        .blue = static_cast<std::uint16_t>(row[2])});
    }

    return rows;
}

assets::Image dither_sky(std::span<const Colour48> rows, const assets::PaletteRegistry& bank) {
    assets::Image picture;
    picture.bits_per_pixel = 8;
    picture.width = SKY_RAMP_WIDTH;
    // A taller ramp than 65535 rows is cut there; no map comes near.
    picture.height =
        static_cast<std::uint16_t>(std::min<std::size_t>(rows.size(), std::numeric_limits<std::uint16_t>::max()));
    picture.stride = SKY_RAMP_WIDTH;
    picture.pixels.assign((static_cast<std::size_t>(picture.height) * picture.stride) + assets::IMAGE_SLACK, 0);
    SkyDither(rows, bank, picture).run();
    return picture;
}

SkyGradient build_sky_gradient(const assets::DirArchive* level, assets::PaletteRegistry& bank,
                               std::size_t bank_used_before, std::int32_t map_height) {
    if (level == nullptr) {
        return {};
    }

    if (bank_used_before <= FAST_PATH_MOST_USED && map_height == STOCK_MAP_HEIGHT) {
        return {.picture = load_picture(*level, "gradient.img", bank), .source = std::nullopt};
    }

    // The key's own colours, read into a throwaway registry over every index.
    assets::PaletteRegistry colours(0, std::numeric_limits<std::uint8_t>::max());
    const auto gradient = load_picture(*level, "gradient.img", colours);
    if (!gradient) {
        return {};
    }

    // As many of the key's colours as the bank has room for, spread evenly
    // over them. WA.exe keeps the colour before when an index is not held;
    // the key's colours hold 0 up to their count, so each one is.
    const auto key_colours = static_cast<std::ptrdiff_t>(colours.added().size());
    const std::ptrdiff_t budget = std::min(BANK_SLOTS - static_cast<std::ptrdiff_t>(bank_used_before), key_colours);
    for (std::ptrdiff_t taken = 0; taken < budget; ++taken) {
        static_cast<void>(bank.find_or_add(colours.colour(static_cast<std::uint8_t>(taken * key_colours / budget))));
    }

    SkyGradient sky;

    // When the whole key fit, it is read again in the bank's indices.
    if (budget == key_colours) {
        sky.source = load_picture(*level, "gradient.img", bank);
    }

    SkyStops stops = sample_sky_stops(*gradient, colours);

    // The sky's top stop is the bank's nearest colour to it, once the key's
    // colours are in; a bank holding none leaves it.
    if (const auto top = held_colour(bank, nearest_index(bank, stops.front()))) {
        stops.front() = widened(*top);
    }

    const std::vector<Colour48> rows = sky_ramp(stops, map_height + SKY_OVERSCAN);
    sky.picture = dither_sky(rows, bank);
    return sky;
}

}  // namespace wh::renderer
