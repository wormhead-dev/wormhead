// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/teams/team_icons.hh>

#include <menu/gfx_sprite.hh>

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/bmp.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/game/teams/team_edit.hh>
#include <wh/ids/sprite_ids.hh>
#include <wh/match_setup/game_data_loader.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

constexpr const char* PALETTE_FILE = "Graphics\\CreateTeam\\speech.bmp";
constexpr std::int32_t WEAPON_SIDE = 68;
// The grey frame round the picture's black field, which the editor's own
// box takes the place of.
constexpr std::int32_t WEAPON_FRAME = (WEAPON_SIDE - SPECIAL_WEAPON_ICON_SIDE) / 2;
constexpr std::uint8_t BACKGROUND_INDEX = 0;
constexpr std::uint8_t OPAQUE = 0xFF;
constexpr std::size_t RGBA = 4;
// The match's graves come from Gfx0.dir, in its standard colours.
constexpr match_setup::GfxArchive GRAVE_ARCHIVE = match_setup::GfxArchive::GFX0;

using Palette = std::array<assets::Rgb, assets::BMP_PALETTE_SIZE>;

// The editor's palette: speech.bmp's colour table, read as Windows reads it.
// None without a whole table.
std::optional<Palette> editor_palette(const filesystem::GameFolder& folder) {
    const auto bytes = folder.read(PALETTE_FILE);
    if (!bytes) {
        return std::nullopt;
    }

    const auto picture = assets::read_bmp(*bytes, assets::BmpReader::WINDOWS);
    if (!picture || picture->colour_table.size() != assets::BMP_PALETTE_SIZE) {
        return std::nullopt;
    }

    Palette palette{};
    std::ranges::copy(picture->colour_table, palette.begin());
    return palette;
}

// The picture at `file` as WA's reader reads it, when it is `width` by
// `height`.
std::optional<assets::BmpPicture> picture_at(const filesystem::GameFolder& folder, const std::string& file,
                                             std::int32_t width, std::int32_t height) {
    const auto bytes = folder.read(file);
    if (!bytes) {
        return std::nullopt;
    }

    auto picture = assets::read_bmp(*bytes, assets::BmpReader::WA);
    if (!picture || picture->width != width || picture->height != height) {
        return std::nullopt;
    }

    return std::move(*picture);
}

// The special weapon's picture inside its frame, `pixels` drawn through
// `palette`, see-through where its black field shows: the pixels of index 0
// that a path of them joins to the edge. Index 0 inside the drawing, as an
// eye's black, stays black.
MenuIcon weapon_icon(std::span<const std::uint8_t> pixels, const Palette& palette) {
    constexpr std::int32_t SIDE = SPECIAL_WEAPON_ICON_SIDE;
    // Places in the icon and in the file, `x` and `y` within the icon.
    const auto place = [](std::int32_t x, std::int32_t y) {
        return (static_cast<std::size_t>(y) * static_cast<std::size_t>(SIDE)) + static_cast<std::size_t>(x);
    };
    const auto index_at = [pixels](std::int32_t x, std::int32_t y) {
        return pixels[(static_cast<std::size_t>(y + WEAPON_FRAME) * static_cast<std::size_t>(WEAPON_SIDE)) +
                      static_cast<std::size_t>(x + WEAPON_FRAME)];
    };

    std::vector<bool> clear(static_cast<std::size_t>(SIDE * SIDE));
    std::vector<std::pair<std::int32_t, std::int32_t>> next;
    const auto reach = [&](std::int32_t x, std::int32_t y) {
        if (x < 0 || y < 0 || x >= SIDE || y >= SIDE || clear[place(x, y)] || index_at(x, y) != BACKGROUND_INDEX) {
            return;
        }

        clear[place(x, y)] = true;
        next.emplace_back(x, y);
    };
    for (std::int32_t along = 0; along < SIDE; ++along) {
        reach(along, 0);
        reach(along, SIDE - 1);
        reach(0, along);
        reach(SIDE - 1, along);
    }

    while (!next.empty()) {
        const auto [x, y] = next.back();
        next.pop_back();
        reach(x + 1, y);
        reach(x - 1, y);
        reach(x, y + 1);
        reach(x, y - 1);
    }

    MenuIcon icon{.width = SIDE, .height = SIDE, .rgba = {}};
    icon.rgba.reserve(clear.size() * RGBA);
    for (std::int32_t y = 0; y < SIDE; ++y) {
        for (std::int32_t x = 0; x < SIDE; ++x) {
            if (clear[place(x, y)]) {
                icon.rgba.insert(icon.rgba.end(), RGBA, std::uint8_t{0});
                continue;
            }

            const assets::Rgb& colour = palette[index_at(x, y)];
            icon.rgba.insert(icon.rgba.end(), {colour.red, colour.green, colour.blue, OPAQUE});
        }
    }

    return icon;
}

// A grave's room, see-through, with `width` by `height` pixels of index
// `indices` drawn at `left`, `top` in `colour`'s colours; index 0, and what
// falls outside the room, isn't drawn.
template <class ColourOf>
MenuIcon grave_room(std::int32_t left, std::int32_t top, std::int32_t width, std::int32_t height,
                    std::span<const std::uint8_t> indices, ColourOf colour) {
    MenuIcon icon{
        .width = GRAVE_ICON_WIDTH,
        .height = GRAVE_ICON_HEIGHT,
        .rgba = std::vector<std::uint8_t>(static_cast<std::size_t>(GRAVE_ICON_WIDTH) * GRAVE_ICON_HEIGHT * RGBA)};
    for (std::int32_t row = 0; row < height; ++row) {
        for (std::int32_t column = 0; column < width; ++column) {
            const std::int32_t x = left + column;
            const std::int32_t y = top + row;
            const std::int32_t from = (row * width) + column;
            const std::uint8_t index = indices[static_cast<std::size_t>(from)];
            if (index == 0 || x < 0 || y < 0 || x >= GRAVE_ICON_WIDTH || y >= GRAVE_ICON_HEIGHT) {
                continue;
            }

            const assets::Rgb drawn = colour(index);
            const std::int32_t to = (y * GRAVE_ICON_WIDTH) + x;
            const auto at = static_cast<std::size_t>(to) * RGBA;
            icon.rgba[at] = drawn.red;
            icon.rgba[at + 1] = drawn.green;
            icon.rgba[at + 2] = drawn.blue;
            icon.rgba[at + 3] = OPAQUE;
        }
    }

    return icon;
}

// The match's built-in grave `sprite` from `gfx`: its first frame, its foot
// on the room's bottom row and the sprite's middle column the room's.
std::optional<MenuIcon> match_grave(const assets::DirArchive& gfx, ids::Sprite sprite) {
    const auto read = gfx_sprite(gfx, sprite);
    if (!read) {
        return std::nullopt;
    }

    const auto frame = read->sprite.frame(0);
    if (!frame) {
        return std::nullopt;
    }

    const assets::SpriteFrame& placed = read->sprite.frames().front();
    const std::int32_t room_left = (read->sprite.width() / 2) - (GRAVE_ICON_WIDTH / 2);
    const std::int32_t room_top = placed.bottom - GRAVE_ICON_HEIGHT;
    return grave_room(placed.left - room_left, placed.top - room_top, frame->width, frame->height, frame->pixels,
                      [&colours = read->colours](std::uint8_t index) { return colours.colour(index); });
}

// A grave picture a team keeps, its foot on the room's bottom row, in the
// middle.
MenuIcon kept_grave(const assets::GravePicture& picture) {
    constexpr auto WIDTH = static_cast<std::int32_t>(assets::GravePicture::WIDTH);
    constexpr auto HEIGHT = static_cast<std::int32_t>(assets::GravePicture::HEIGHT);
    return grave_room((GRAVE_ICON_WIDTH - WIDTH) / 2, GRAVE_ICON_HEIGHT - HEIGHT, WIDTH, HEIGHT, picture.pixels,
                      [&picture](std::uint8_t index) { return picture.palette.at(index).colour; });
}

}  // namespace

std::optional<MenuIcon> special_weapon_icon(const filesystem::GameFolder& folder, assets::TeamWeapon weapon) {
    const auto palette = editor_palette(folder);
    const std::string file = std::format("Graphics\\CreateTeam\\Specials\\sw{}.bmp", static_cast<int>(weapon) + 1);
    const auto picture = palette ? picture_at(folder, file, WEAPON_SIDE, WEAPON_SIDE) : std::nullopt;
    if (!picture) {
        return std::nullopt;
    }

    return weapon_icon(picture->pixels, *palette);
}

BuiltInGraveIcons built_in_grave_icons(const filesystem::GameFolder& folder) {
    BuiltInGraveIcons icons{};
    const auto gfx = match_setup::open_archive(folder, match_setup::gfx_archive_path(GRAVE_ARCHIVE));
    if (!gfx) {
        return icons;
    }

    for (std::size_t grave = 0; grave < icons.size(); ++grave) {
        const auto sprite = static_cast<ids::Sprite>(std::to_underlying(ids::Sprite::GRAVE1) + grave);
        icons.at(grave) = match_grave(*gfx, sprite);
    }

    return icons;
}

std::optional<MenuIcon> grave_icon(const BuiltInGraveIcons& built_in, const assets::Team& team) {
    if (team.grave >= 0) {
        const auto grave = static_cast<std::size_t>(team.grave);
        return grave < built_in.size() ? built_in.at(grave) : std::nullopt;
    }

    if (!team.custom_grave) {
        return std::nullopt;
    }

    return kept_grave(team.custom_grave->picture);
}

}  // namespace wh::game
