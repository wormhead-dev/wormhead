// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/world/land_art.hh>

#include <wh/math/wrapping.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/clipped.hh>
#include <wh/sim/state/rules.hh>

#include <algorithm>

namespace wh::renderer::match_view {

namespace {

using math::wrapping_add;
using math::wrapping_sub;

constexpr std::int32_t BITS_A_BYTE = 8;
constexpr std::int32_t WORD_BYTES = 4;
constexpr std::int32_t SOIL_SIDE = 256;
constexpr std::uint32_t SOIL_WRAP = 0xFF;

// floor(sqrt(value)) for value >= 0: the game's square root, truncated.
std::int64_t whole_root(std::int64_t value) {
    std::int64_t root = 0;
    std::int64_t bit = std::int64_t{1} << 62;
    while (bit > value) {
        bit >>= 2;
    }
    while (bit != 0) {
        if (value >= root + bit) {
            value -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }

        bit >>= 2;
    }

    return root;
}

std::uint8_t soil_at(std::span<const std::uint8_t> soil, std::int32_t x, std::int32_t y) {
    const auto column = static_cast<std::uint32_t>(x) & SOIL_WRAP;
    const auto row = static_cast<std::uint32_t>(y) & SOIL_WRAP;
    return soil[(static_cast<std::size_t>(row) * SOIL_SIDE) + column];
}

// A centred square stencil's top left and the restore rectangle it covers.
LandRect centred(std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height) {
    return {.left = x - (width / 2),
            .top = y - (height / 2),
            .right = x + (width - (width / 2)),
            .bottom = y + (height - (height / 2))};
}

// The three row operations, a pixel at a time: the recoloured art first.
void carve_pixel(LandArt& land, std::int32_t x, std::int32_t y) {
    const bool shown = land.display.at(x, y);

    if (land.layer_art != nullptr) {
        land.layer_art->put_pixel(x, y, shown ? soil_at(land.layer_soil, x, y) : 0);
    }

    land.art->put_pixel(x, y, shown ? soil_at(land.soil, x, y) : 0);
    land.collision.set(x, y, false);
}

void rim_pixel(LandArt& land, std::int32_t x, std::int32_t y) {
    if (!land.collision.at(x, y)) {
        return;
    }

    land.art->put_pixel(x, y, land.rim);

    if (land.layer_art != nullptr) {
        land.layer_art->put_pixel(x, y, land.layer_rim);
    }
}

void clear_pixel(LandArt& land, std::int32_t x, std::int32_t y) {
    land.art->put_pixel(x, y, 0);

    if (land.layer_art != nullptr) {
        land.layer_art->put_pixel(x, y, 0);
    }

    land.display.set(x, y, false);
}

// The border's strips are 8 pixels deep; the stripes start 4 pixels in.
constexpr std::int32_t BORDER_DEPTH = 8;
constexpr std::int32_t STRIPE_SHIFT = 3;
constexpr std::int32_t STRIPE_OFFSET = 4;

// One pixel of the border: through each layer's own clipped pixel write, so a
// mask smaller than the art keeps to itself.
void border_pixel(LandArt& land, const BorderColours& colours, std::int32_t x, std::int32_t y) {
    if (x < land.collision.width && y < land.collision.height) {
        land.collision.set(x, y, true);
    }

    const auto stripe = static_cast<std::size_t>(((x - y + STRIPE_OFFSET) >> STRIPE_SHIFT) & 1);
    land.art->put_pixel(x, y, colours.art.at(stripe));

    if (land.layer_art != nullptr) {
        land.layer_art->put_pixel(x, y, colours.layer.at(stripe));
    }
}

}  // namespace

bool BitPlane::at(std::int32_t x, std::int32_t y) const {
    return BitMask{.bytes = bytes, .stride = stride, .width = width, .height = height}.at(x, y);
}

bool BitMask::at(std::int32_t x, std::int32_t y) const {
    const auto byte = bytes[(static_cast<std::size_t>(y) * static_cast<std::size_t>(stride)) +
                            static_cast<std::size_t>(x / BITS_A_BYTE)];
    return ((byte >> (x % BITS_A_BYTE)) & 1U) != 0;
}

void BitPlane::set(std::int32_t x, std::int32_t y, bool on) const {
    std::uint8_t& byte = bytes[(static_cast<std::size_t>(y) * static_cast<std::size_t>(stride)) +
                               static_cast<std::size_t>(x / BITS_A_BYTE)];
    const auto bit = static_cast<std::uint8_t>(1U << (x % BITS_A_BYTE));
    byte = static_cast<std::uint8_t>(on ? (byte | bit) : (byte & ~bit));
}

BitPicture::BitPicture(std::int32_t width, std::int32_t height)
    : width_(width)
    , height_(height)
    , stride_((((width + BITS_A_BYTE - 1) / BITS_A_BYTE) + WORD_BYTES - 1) & ~(WORD_BYTES - 1))
    , bytes_(static_cast<std::size_t>(stride_) * static_cast<std::size_t>(height), 0) {}

BitPlane BitPicture::plane() { return {.bytes = bytes_, .stride = stride_, .width = width_, .height = height_}; }

BitMask BitPicture::mask() const { return {.bytes = bytes_, .stride = stride_, .width = width_, .height = height_}; }

void BitPicture::fill_circle(bool on, std::int32_t centre_x, std::int32_t centre_y, std::int32_t radius) {
    const BitPlane bits = plane();
    const auto put = [&](std::int32_t x, std::int32_t y) {
        if (x >= 0 && x < width_ && y >= 0 && y < height_) {
            bits.set(x, y, on);
        }
    };
    const auto r = static_cast<std::int64_t>(radius);

    for (std::int32_t row = 0; row < radius; ++row) {
        const auto k = static_cast<std::int64_t>(row);
        const auto half = static_cast<std::int32_t>(whole_root((r * r) + r - (k * (k + 1))));
        for (std::int32_t step = 0; step < half; ++step) {
            put(centre_x - step, centre_y - row);
            put(centre_x + step, centre_y - row);
            put(centre_x - step, centre_y + row);
            put(centre_x + step, centre_y + row);
        }
    }
}

bool edit_land(LandArt& land, const BitMask& mask, std::int32_t left, std::int32_t top, LandEdit edit) {
    const std::int32_t right = wrapping_add(left, mask.width);
    const std::int32_t bottom = wrapping_add(top, mask.height);
    if (left >= land.width || right <= land.clip_left || top >= land.height || bottom <= land.clip_top) {
        return false;
    }

    const std::int32_t from_x = std::max(left, land.clip_left);
    const std::int32_t to_x = std::min(right, land.width);
    const std::int32_t from_y = std::max(top, land.clip_top);
    const std::int32_t to_y = std::min(bottom, land.height);
    if (from_x == to_x || from_y == to_y) {
        return false;
    }

    for (std::int32_t y = from_y; y < to_y; ++y) {
        for (std::int32_t x = from_x; x < to_x; ++x) {
            if (!mask.at(x - left, y - top)) {
                continue;
            }

            if (edit == LandEdit::CARVE) {
                carve_pixel(land, x, y);
            } else if (edit == LandEdit::RIM) {
                rim_pixel(land, x, y);
            } else {
                clear_pixel(land, x, y);
            }
        }
    }

    return true;
}

CraterStencils make_crater_stencils() {
    constexpr std::int32_t STEP = 94;
    constexpr auto CLASSES = static_cast<std::int32_t>(CraterStencils::CLASSES);
    constexpr std::int32_t RING_WIDTH = 5;
    constexpr std::int32_t SMALLEST_DISC = 6;
    CraterStencils stencils;

    for (std::int32_t size_class = 0; size_class < CLASSES; ++size_class) {
        const std::int32_t inner = ((STEP * size_class) / (CLASSES - 1)) + SMALLEST_DISC;
        const std::int32_t outer = inner + RING_WIDTH;
        const std::int32_t side = (2 * outer) + 1;
        BitPicture& disc = stencils.discs.emplace_back(side, side);
        disc.fill_circle(true, outer, outer, inner);
        BitPicture& ring = stencils.rings.emplace_back(side, side);
        ring.fill_circle(true, outer, outer, outer);
        ring.fill_circle(false, outer, outer, inner);
    }

    return stencils;
}

std::optional<LandRect> carve_crater(LandArt& land, const CraterStencils& stencils, std::int32_t radius, std::int32_t x,
                                     std::int32_t y, const CraterRules& rules) {
    constexpr std::int32_t STENCIL_LIMIT = 100;
    constexpr std::int32_t CIRCLE_LIMIT = 200;
    constexpr std::int32_t BACKGROUND_RADIUS = 75;
    constexpr std::int32_t CLASSES = static_cast<std::int32_t>(CraterStencils::CLASSES) - 1;
    constexpr std::int32_t INNER_SCALE = 130;
    constexpr std::int32_t RING_WIDTH = 5;
    constexpr std::int32_t CIRCLE_INNER_NUMERATOR = 10;
    constexpr std::int32_t CIRCLE_INNER_DENOMINATOR = 13;

    if (land.frozen) {
        return std::nullopt;
    }

    if (radius < 0) {
        radius = 0;
    } else if (radius > STENCIL_LIMIT) {
        if (!sim::Rules{rules.logic_version}.crater_own_disc()) {
            radius = STENCIL_LIMIT;
        } else {
            radius = std::min(radius, CIRCLE_LIMIT);
            const std::int32_t half = radius + RING_WIDTH;
            const std::int32_t side = (2 * half) + 1;
            BitPicture disc(side, side);
            BitPicture ring(side, side);
            const LandRect around = centred(x, y, side, side);

            if (!rules.keep_background) {
                disc.fill_circle(true, half, half, CIRCLE_INNER_NUMERATOR * radius / CIRCLE_INNER_DENOMINATOR);
                static_cast<void>(edit_land(land, disc.mask(), around.left, around.top, LandEdit::CLEAR));
            }

            disc.fill_circle(true, half, half, radius);
            ring.fill_circle(true, half, half, half);
            ring.fill_circle(false, half, half, radius);
            static_cast<void>(edit_land(land, disc.mask(), around.left, around.top, LandEdit::CARVE));
            static_cast<void>(edit_land(land, ring.mask(), around.left, around.top, LandEdit::RIM));
            return around;
        }
    }

    const std::int32_t scaled = CLASSES * radius;
    const auto size_class = static_cast<std::size_t>(scaled / STENCIL_LIMIT);

    if (!rules.keep_background && radius >= BACKGROUND_RADIUS) {
        const BitPicture& inner = stencils.discs.at(static_cast<std::size_t>(scaled / INNER_SCALE));
        const LandRect inside = centred(x, y, inner.width(), inner.height());
        static_cast<void>(edit_land(land, inner.mask(), inside.left, inside.top, LandEdit::CLEAR));
    }

    const BitPicture& disc = stencils.discs.at(size_class);
    const BitPicture& ring = stencils.rings.at(size_class);
    const LandRect around = centred(x, y, disc.width(), disc.height());
    static_cast<void>(edit_land(land, disc.mask(), around.left, around.top, LandEdit::CARVE));
    static_cast<void>(edit_land(land, ring.mask(), around.left, around.top, LandEdit::RIM));
    return around;
}

LandRect cut_land(LandArt& land, const LandShape& shape, std::int32_t x, std::int32_t y) {
    const std::int32_t left = wrapping_sub(x, shape.hot_x);
    const std::int32_t top = wrapping_sub(y, shape.hot_y);
    const LandRect around{
        .left = left, .top = top, .right = wrapping_add(left, shape.width), .bottom = wrapping_add(top, shape.height)};

    if (!land.frozen) {
        static_cast<void>(edit_land(land, shape.exact, left, top, LandEdit::CARVE));

        if (shape.grown) {
            static_cast<void>(edit_land(land, *shape.grown, left, top, LandEdit::RIM));
        }
    }

    return around;
}

std::expected<LandRect, renderer::BlitFault> land_image(LandArt& land, const renderer::ImageView& image,
                                                        const std::optional<renderer::ImageView>& layer, std::int32_t x,
                                                        std::int32_t y) {
    constexpr std::int32_t SKIP_ZERO = 1;  // the picture blit's mode 1
    const renderer::ImageView& framed = layer ? *layer : image;
    const std::int32_t left = wrapping_sub(x, framed.width / 2);
    const std::int32_t top = wrapping_sub(y, framed.height / 2);
    const std::int32_t image_left = wrapping_sub(x, image.width / 2);
    const std::int32_t image_top = wrapping_sub(y, image.height / 2);

    for (std::int32_t row = 0; row < image.height; ++row) {
        for (std::int32_t column = 0; column < image.width; ++column) {
            const std::int32_t px = image_left + column;
            const std::int32_t py = image_top + row;
            if (image.at(column, row).value_or(0) != 0 && px >= 0 && px < land.collision.width && py >= 0 &&
                py < land.collision.height) {
                land.collision.set(px, py, true);
            }
        }
    }

    if (const auto drawn = renderer::blit_rect(*land.art, {.x = image_left,
                                                           .y = image_top,
                                                           .width = image.width,
                                                           .height = image.height,
                                                           .source = image,
                                                           .transform = SKIP_ZERO});
        !drawn) {
        return std::unexpected(drawn.error());
    }

    if (layer && land.layer_art != nullptr) {
        if (const auto drawn = renderer::blit_rect(*land.layer_art, {.x = left,
                                                                     .y = top,
                                                                     .width = layer->width,
                                                                     .height = layer->height,
                                                                     .source = *layer,
                                                                     .transform = SKIP_ZERO});
            !drawn) {
            return std::unexpected(drawn.error());
        }
    }

    return LandRect{.left = left,
                    .top = top,
                    .right = wrapping_add(left, framed.width),
                    .bottom = wrapping_add(top, framed.height)};
}

LandRect draw_map_border(LandArt& land, const BorderEdges& edges, const BorderColours& colours) {
    const std::int32_t width = land.art->width();
    const std::int32_t height = land.art->height();
    const auto strip = [&](std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom) {
        for (std::int32_t y = std::max(top, 0); y < bottom; ++y) {
            for (std::int32_t x = std::max(left, 0); x < right; ++x) {
                border_pixel(land, colours, x, y);
            }
        }
    };

    if (edges.left) {
        land.clip_left = BORDER_DEPTH;
        strip(0, 0, BORDER_DEPTH, height);
    }

    if (edges.right) {
        land.width = width - BORDER_DEPTH;
        strip(width - BORDER_DEPTH, 0, width, height);
    }

    if (edges.top) {
        land.clip_top = BORDER_DEPTH;
        strip(0, 0, width, BORDER_DEPTH);
    }

    if (edges.bottom) {
        land.height = height - BORDER_DEPTH;
        strip(0, height - BORDER_DEPTH, width, height);
    }

    return {.left = 0, .top = 0, .right = width, .bottom = height};
}

LandRect flood_land_row(LandArt& land, std::int32_t water_level) {
    const std::int32_t width = land.collision.width;
    const std::int32_t below = wrapping_add(water_level, 1);
    renderer::fill_rect_clipped(*land.art, 0, water_level, width, below, 0);

    if (land.layer_art != nullptr) {
        renderer::fill_rect_clipped(*land.layer_art, 0, water_level, width, below, 0);
    }

    if (water_level >= 0 && water_level < land.collision.height) {
        for (std::int32_t x = 0; x < width; ++x) {
            land.collision.set(x, water_level, false);
        }
    }

    return {.left = 0, .top = water_level, .right = width, .bottom = below};
}

std::optional<LandRect> cut_land_columns(LandArt& land, std::int32_t left, std::int32_t right) {
    const LandRect cut{.left = std::max(left, land.clip_left),
                       .top = land.clip_top,
                       .right = std::min(right, land.width),
                       .bottom = land.height};
    if (cut.left >= cut.right || cut.top >= cut.bottom) {
        return std::nullopt;
    }

    renderer::fill_rect_clipped(*land.art, cut.left, cut.top, cut.right, cut.bottom, 0);

    if (land.layer_art != nullptr) {
        renderer::fill_rect_clipped(*land.layer_art, cut.left, cut.top, cut.right, cut.bottom, 0);
    }

    for (std::int32_t y = std::max(cut.top, 0); y < std::min(cut.bottom, land.collision.height); ++y) {
        for (std::int32_t x = std::max(cut.left, 0); x < std::min(cut.right, land.collision.width); ++x) {
            land.collision.set(x, y, false);
            land.display.set(x, y, false);
        }
    }

    return cut;
}

}  // namespace wh::renderer::match_view
