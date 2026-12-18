// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/world/land_view.hh>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <variant>

namespace wh::renderer::match_view {

namespace {

constexpr std::int32_t SOIL_SIDE = 256;
constexpr std::int32_t BITS_A_BYTE = 8;
constexpr std::int32_t WORD_BYTES = 4;

// A 1-bit row's bytes as the game rounds them: whole 32-bit words.
constexpr std::int32_t mask_stride(std::int32_t width) {
    return (((width + BITS_A_BYTE - 1) / BITS_A_BYTE) + WORD_BYTES - 1) & ~(WORD_BYTES - 1);
}

// The whole pixel the crater code takes from a 16.16 coordinate: its high word
// as a signed 16-bit value.
std::int32_t pixel_of(math::Fixed value) {
    return static_cast<std::int16_t>(static_cast<std::uint32_t>(value.raw()) >> 16);
}

// A 1-bit layer's rows, `stride` bytes each, or all clear without one.
std::vector<std::uint8_t> mask_rows(const std::optional<assets::Image>& layer, std::int32_t stride,
                                    std::int32_t height) {
    std::vector<std::uint8_t> rows(static_cast<std::size_t>(stride) * static_cast<std::size_t>(height), 0);

    if (layer) {
        for (std::int32_t y = 0; y < std::min<std::int32_t>(height, layer->height); ++y) {
            const auto from = layer->row(static_cast<std::uint16_t>(y));
            const auto count = std::min(from.size(), static_cast<std::size_t>(stride));
            std::copy_n(from.begin(), count, rows.begin() + (static_cast<std::ptrdiff_t>(y) * stride));
        }
    }

    return rows;
}

}  // namespace

LandView::LandView(const renderer::LandArt& land, const sim::MatchState& match)
    : art_(land.land.art.width, land.land.art.height)
    , mask_stride_(mask_stride(land.land.art.width))
    , collision_(mask_rows(land.land.collision, mask_stride_, land.land.art.height))
    , display_(mask_rows(land.land.mask, mask_stride_, land.land.art.height))
    , soil_(static_cast<std::size_t>(SOIL_SIDE) * SOIL_SIDE, 0)
    , rim_(land.fill_index)
    , layer_rim_(land.edge_index)
    , clip_left_(match.landscape.clip_left)
    , clip_top_(match.landscape.clip_top)
    , clip_right_(match.landscape.clip_right)
    , clip_bottom_(match.landscape.clip_bottom)
    , frozen_(match.landscape.indestructible)
    , rules_{.logic_version = match.settings.logic_version, .keep_background = match.settings.pixel_bug}
    , stencils_(make_crater_stencils())
    , shapes_(match.setup.landscape_cuts)
    , water_level_(match.data.frame.water_level) {
    const assets::Image& art = land.land.art;
    for (std::int32_t y = 0; y < art.height; ++y) {
        for (std::int32_t x = 0; x < art.width; ++x) {
            art_.put_pixel(x, y, art.pixel(x, y));
        }
    }

    for (std::int32_t y = 0; y < SOIL_SIDE; ++y) {
        for (std::int32_t x = 0; x < SOIL_SIDE; ++x) {
            soil_[(static_cast<std::size_t>(y) * SOIL_SIDE) + static_cast<std::size_t>(x)] = land.tile.pixel(x, y);
        }
    }

    // Every edge with indestructible_border set, else the top alone on a map
    // whose land.dat has a border. The match's clip has the strips' already
    // (wh::sim::setup::apply_map_border).
    const bool every_edge = match.settings.roof_without_border;
    if (every_edge || match.setup.has_border) {
        LandArt edited = edit();
        static_cast<void>(draw_map_border(edited,
                                          {.left = every_edge, .right = every_edge, .top = true, .bottom = every_edge},
                                          {.art = land.border_colours, .layer = {}}));
    }

    changes_.push_back({.left = 0, .top = 0, .right = art.width, .bottom = art.height});
}

LandArt LandView::edit() {
    return {.art = &art_,
            .collision = {.bytes = collision_, .stride = mask_stride_, .width = art_.width(), .height = art_.height()},
            .display = {.bytes = display_, .stride = mask_stride_, .width = art_.width(), .height = art_.height()},
            .soil = soil_,
            .layer_art = nullptr,
            .layer_soil = {},
            .rim = rim_,
            .layer_rim = layer_rim_,
            .clip_left = clip_left_,
            .clip_top = clip_top_,
            .width = clip_right_,
            .height = clip_bottom_,
            .frozen = frozen_};
}

void LandView::on_event(const sim::MatchEvent& event) {
    if (const auto* const cut_out = std::get_if<sim::LandCut>(&event)) {
        if (cut_out->type >= 0) {
            cut(static_cast<std::size_t>(cut_out->type), cut_out->x, cut_out->y);
        }

        return;
    }

    if (const auto* const zone = std::get_if<sim::ZoneCut>(&event)) {
        LandArt land = edit();
        for (const auto& [from, to] : {std::pair{clip_left_, zone->left}, std::pair{zone->right, clip_right_}}) {
            if (const auto changed = cut_land_columns(land, from, to)) {
                changes_.push_back(*changed);
            }
        }

        return;
    }

    const auto* const blast = std::get_if<sim::ExplosionEffects>(&event);
    if (blast == nullptr) {
        return;
    }

    LandArt land = edit();
    if (const auto changed = carve_crater(land, stencils_, blast->crater_radius, pixel_of(blast->blast.x),
                                          pixel_of(blast->blast.y), rules_)) {
        changes_.push_back(*changed);
    }
}

void LandView::after_step(const sim::MatchState& match) {
    const std::int32_t level = match.data.frame.water_level;
    while (water_level_ > level) {
        --water_level_;
        LandArt land = edit();
        changes_.push_back(flood_land_row(land, water_level_));
    }

    water_level_ = level;
}

void LandView::cut(std::size_t type, std::int32_t x, std::int32_t y) {
    const std::optional<LandShape> shape = shapes_.shape(type);
    if (!shape) {
        return;
    }

    LandArt land = edit();
    changes_.push_back(cut_land(land, *shape, x, y));
}

std::expected<void, renderer::BlitFault> LandView::land(const renderer::ImageView& image, std::int32_t x,
                                                        std::int32_t y) {
    LandArt land = edit();
    const auto changed = land_image(land, image, std::nullopt, x, y);
    if (!changed) {
        return std::unexpected(changed.error());
    }

    changes_.push_back(*changed);
    return {};
}

std::vector<LandRect> LandView::take_changes() { return std::exchange(changes_, {}); }

LandSnapshot LandView::keep() const {
    const auto pixels = art_.pixels();
    return {.art = {pixels.begin(), pixels.end()},
            .collision = collision_,
            .display = display_,
            .water_level = water_level_};
}

void LandView::put_back(const LandSnapshot& snapshot) {
    std::ranges::copy(snapshot.art, art_.bytes().begin());
    collision_ = snapshot.collision;
    display_ = snapshot.display;
    water_level_ = snapshot.water_level;
    changes_.push_back({.left = 0, .top = 0, .right = art_.width(), .bottom = art_.height()});
}

BitMask LandView::collision() const {
    return {.bytes = collision_, .stride = mask_stride_, .width = art_.width(), .height = art_.height()};
}

BitMask LandView::display() const {
    return {.bytes = display_, .stride = mask_stride_, .width = art_.width(), .height = art_.height()};
}

}  // namespace wh::renderer::match_view
