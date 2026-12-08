// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/game_data_loader.hh>

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/sprites/glyph_timings.hh>
#include <wh/sim/setup/collision_shapes.hh>
#include <wh/sim/setup/target_images.hh>

#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace wh::match_setup {

namespace {

// One picture of the primary archive, as the shapes read it. Its colours do
// not change which pixels are solid; each read gets its own registry.
std::optional<sim::setup::ShapePicture> read_picture(const assets::DirArchive& archive, std::string_view name) {
    const auto found = archive.find(name);
    if (!found) {
        return std::nullopt;
    }

    const auto record = archive.record(*found);
    if (!record) {
        return std::nullopt;
    }

    assets::PaletteRegistry registry(1, 255);
    const auto read = assets::read_image(*record, registry, assets::PixelAlignment::DWORD);
    if (!read) {
        return std::nullopt;
    }

    const assets::Image& image = read->image;
    sim::setup::ShapePicture picture{.width = image.width, .height = image.height, .pixels = {}};
    picture.pixels.reserve(static_cast<std::size_t>(image.width) * image.height);

    for (std::int32_t y = 0; y < image.height; ++y) {
        for (std::int32_t x = 0; x < image.width; ++x) {
            picture.pixels.push_back(image.pixel(x, y));
        }
    }

    return picture;
}

std::optional<sim::setup::ShapeSources> read_shape_sources(const assets::DirArchive& archive) {
    sim::setup::ShapeSources sources;
    auto masks = read_picture(archive, "masks.img");
    if (!masks) {
        return std::nullopt;
    }

    sources.masks = std::move(*masks);

    for (std::size_t arrow = 0; arrow < sim::setup::AIM_ARROW_COUNT; ++arrow) {
        auto picture = read_picture(archive, std::format("arrow{:02}.img", arrow));
        if (!picture) {
            return std::nullopt;
        }

        sources.aim_arrows[arrow] = std::move(*picture);
    }

    return sources;
}

// stopsign.img and the girders grds0.img..grds8.img, grdl0.img..grdl8.img (the
// weapon panel's, from the primary archive).
std::optional<sim::setup::TargetSources> read_target_sources(const assets::DirArchive& archive) {
    sim::setup::TargetSources sources;
    auto stop_sign = read_picture(archive, "stopsign.img");
    if (!stop_sign) {
        return std::nullopt;
    }

    sources.stop_sign = std::move(*stop_sign);

    for (std::size_t angle = 0; angle < sim::setup::GIRDER_ANGLES; ++angle) {
        auto short_girder = read_picture(archive, std::format("grds{}.img", angle));
        auto long_girder = read_picture(archive, std::format("grdl{}.img", angle));
        if (!short_girder || !long_girder) {
            return std::nullopt;
        }

        sources.short_girders[angle] = std::move(*short_girder);
        sources.long_girders[angle] = std::move(*long_girder);
    }

    return sources;
}

}  // namespace

std::optional<assets::DirArchive> open_archive(const filesystem::GameFolder& folder, std::string_view relative) {
    auto bytes = folder.read(relative);
    if (!bytes) {
        return std::nullopt;
    }

    auto archive = assets::DirArchive::open(std::move(*bytes));
    if (!archive) {
        return std::nullopt;
    }

    return std::move(*archive);
}

std::expected<sim::setup::GameData, GameDataError> load_game_data(const filesystem::GameFolder& folder,
                                                                  GfxArchive archive, std::string_view level_directory,
                                                                  std::int32_t settings_version) {
    const auto gfx = open_archive(folder, gfx_archive_path(archive));
    const auto water = open_archive(folder, WATER_ARCHIVE_PATH);
    if (!gfx || !water) {
        return std::unexpected(GameDataError::ARCHIVE_MISSING);
    }

    std::optional<assets::DirArchive> level;

    if (!level_directory.empty()) {
        level = open_archive(folder, std::string(level_directory) + "\\Level.dir");

        if (!level) {
            return std::unexpected(GameDataError::ARCHIVE_MISSING);
        }
    }

    const auto timings = assets::match_glyph_timings({.gfx = *gfx, .water = *water, .level = level ? &*level : nullptr},
                                                     settings_version);
    if (!timings) {
        return std::unexpected(GameDataError::SPRITE_UNREADABLE);
    }

    const auto shapes = read_shape_sources(*gfx);
    if (!shapes) {
        return std::unexpected(GameDataError::MASKS_UNREADABLE);
    }

    const auto targets = read_target_sources(*gfx);
    if (!targets) {
        return std::unexpected(GameDataError::TARGETS_UNREADABLE);
    }

    sim::setup::GameData data;
    data.shapes = sim::setup::build_collision_shapes(*shapes);
    data.target_images = sim::setup::build_target_images(*targets, settings_version);
    data.arrow_images = sim::setup::build_arrow_images(shapes->aim_arrows);
    data.landscape_cuts = sim::setup::build_landscape_cuts(shapes->masks);

    for (std::size_t id = 0; id < timings->size(); ++id) {
        if (const auto& timing = (*timings)[id]) {
            data.glyphs[id] =
                sim::GlyphTiming{.speed = timing->speed, .wraps = timing->wraps, .divisor = timing->divisor};
        }
    }

    return data;
}

}  // namespace wh::match_setup
