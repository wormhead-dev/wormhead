// SPDX-License-Identifier: GPL-3.0-or-later
// The theme pictures the generator loads.
#include <landgen/theme_art.hh>

#include <landgen/picture_ops.hh>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace wh::assets::landgen {

namespace {

// The theme's own soil and grass are loaded when the quota is not 0 or the
// registry holds at most this many colours.
constexpr std::size_t MAX_COLOURS_FOR_THEME_ART = 0x41;
// The stand-ins otherwise.
constexpr std::uint16_t BLANK_SOIL_SIZE = 0x100;
constexpr std::uint16_t BLANK_GRASS_WIDTH = 0x88;
constexpr std::uint16_t BLANK_GRASS_HEIGHT = 0x10;
constexpr std::int32_t GIRDER_COLOUR_X = 0x80;
constexpr std::uint8_t BLANK_GIRDER_COLOUR = 1;

}  // namespace

LandBuildFailure build_failure(LandBuildError error, std::string detail) {
    return LandBuildFailure{.error = error, .detail = std::move(detail), .write_error = std::nullopt};
}

std::expected<std::optional<Image>, LandBuildFailure> load_picture(const DirArchive& level, std::string_view name,
                                                                   PaletteRegistry& registry) {
    const auto entry = level.find(name);
    if (!entry) {
        return std::nullopt;
    }

    const auto record = level.record(*entry);
    if (!record) {
        return std::unexpected(build_failure(LandBuildError::THEME_UNREADABLE, std::string(name)));
    }

    auto read = read_image(*record, registry, PixelAlignment::DWORD);
    if (!read) {
        return std::unexpected(build_failure(LandBuildError::THEME_UNREADABLE, std::string(name)));
    }

    return std::move(read->image);
}

std::expected<ThemeArt, LandBuildFailure> load_theme_art(const DirArchive& level, std::uint16_t quota,
                                                         PaletteRegistry& registry) {
    ThemeArt art;
    const auto load = [&](std::string_view name, std::optional<Image>& into) -> std::expected<void, LandBuildFailure> {
        auto picture = load_picture(level, name, registry);
        if (!picture) {
            return std::unexpected(picture.error());
        }

        into = std::move(*picture);
        return {};
    };

    if (quota != 0 || registry.added().size() <= MAX_COLOURS_FOR_THEME_ART) {
        for (const auto& [name, into] :
             {std::pair<std::string_view, std::optional<Image>*>{"soil.img", &art.soil}, {"grass.img", &art.grass}}) {
            if (auto loaded = load(name, *into); !loaded) {
                return std::unexpected(loaded.error());
            }
        }
    } else {
        art.soil = blank_picture(8, BLANK_SOIL_SIZE, BLANK_SOIL_SIZE);
        art.grass = blank_picture(8, BLANK_GRASS_WIDTH, BLANK_GRASS_HEIGHT);
        set_pixel(*art.grass, GIRDER_COLOUR_X, 0, BLANK_GIRDER_COLOUR);
    }

    if (quota == 0) {
        return art;
    }

    for (const auto& [name, into] :
         {std::pair<std::string_view, std::optional<Image>*>{"bridge-l.img", &art.bridge_left},
          {"bridge.img", &art.bridge},
          {"bridge-r.img", &art.bridge_right}}) {
        if (auto loaded = load(name, *into); !loaded) {
            return std::unexpected(loaded.error());
        }
    }

    return art;
}

}  // namespace wh::assets::landgen
