// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/art/match_art.hh>

#include <art/archive_picture.hh>

#include <wh/assets/pictures/image.hh>
#include <wh/assets/sprites/glyph_timings.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/assets/sprites/sprite_table.hh>
#include <wh/ids/sprite_ids.hh>
#include <wh/renderer/art/loading_art.hh>

#include <format>
#include <optional>
#include <string_view>
#include <utility>

namespace wh::renderer {

namespace {

// The old logic versions that open a secondary GfxC archive: before 33 with a
// numbered archive, before -2 otherwise.
constexpr std::int32_t NUMBERED_SECONDARY_BEFORE = 33;
constexpr std::int32_t PLAIN_SECONDARY_BEFORE = -2;
// Below logic -1 the UI's allocations come after phone.spr's and grds0.img's
// colours.
constexpr std::int32_t PRELOAD_BEFORE = -1;
constexpr std::uint16_t WATER_LAYER = std::to_underlying(ids::Sprite::LAYER);
constexpr std::uint16_t THEME_BACK = std::to_underlying(ids::Sprite::BACK);
// The UI table's entries the art reads: the land's fill, the flags' border and
// the map border's stripes.
constexpr std::size_t UI_LAND_FILL = 7;
constexpr std::size_t UI_FLAG_BORDER = 8;
constexpr std::size_t UI_BORDER_EVEN = 1;
constexpr std::size_t UI_BORDER_ODD = 4;
// The steps of the loading the game counts itself, before the sprite tables.
constexpr std::int32_t OWN_STEPS = 2;

// A sprite read for its colours alone (the UI table's preload of phone.spr).
void preload_sprite(const assets::DirArchive& archive, std::string_view name, assets::PaletteRegistry& bank) {
    const auto found = archive.find(name);
    if (!found) {
        return;
    }

    const auto record = archive.record(*found);
    if (record) {
        [[maybe_unused]] const auto colours_only = assets::read_sprite(*record, bank);
    }
}

// The UI colours: colours.img from a numbered archive, else the allocated
// table.
void fill_ui(MatchArt& art, const MatchArtFiles& files, const MatchArtOptions& options) {
    assets::PaletteRegistry& bank = art.banks.sprites;

    if (files.numbered) {
        if (const auto colours = load_picture(files.gfx, "colours.img", bank)) {
            art.ui = ui_palette_from_colours(*colours);
            return;
        }
    } else if (options.logic_version < PRELOAD_BEFORE) {
        preload_sprite(files.gfx, "phone.spr", bank);
        static_cast<void>(load_picture(files.gfx, "grds0.img", bank));
    }

    art.ui = allocate_ui_palette(bank, options.colour_set);
}

}  // namespace

// A match's loading, the art in its order.
std::expected<MatchArt, MatchArtError> build_match_art(const MatchArtFiles& files, const MatchArtOptions& options,
                                                       const assets::LoadStep& step) {
    if (files.teams.size() > MAX_TEAMS) {
        return std::unexpected(MatchArtProblem::TOO_MANY_TEAMS);
    }

    const std::int32_t secondary_before = files.numbered ? NUMBERED_SECONDARY_BEFORE : PLAIN_SECONDARY_BEFORE;
    if (options.logic_version < secondary_before) {
        return std::unexpected(MatchArtProblem::SECONDARY_ARCHIVE_NEEDED);
    }

    auto sprites = std::make_unique<SpriteSet>();
    Palette palette{};

    if (!options.headless) {
        if (auto icon = register_loading_icon(*sprites, files.gfx, palette); !icon) {
            return std::unexpected(icon.error());
        }
    }

    // Fresh slots always have room for the three banks.
    PaletteSlots slots;
    auto banks = create_sprite_banks(slots, files.numbered, options.logic_version).value();
    MatchArt art{.slots = slots, .banks = banks, .sprites = std::move(sprites), .palette = palette};
    fill_ui(art, files, options);

    if (!options.headless) {
        if (auto fonts = register_hud_fonts(art.fonts, files.gfx, art.banks.sprites, art.ui, files.files); !fonts) {
            return std::unexpected(fonts.error());
        }
    }

    auto land = load_land_art(files.land_dat, files.level, art.banks.landscape,
                              {.ui_fill = art.ui.at(UI_LAND_FILL),
                               .secondary_edge = 0,
                               .local_build_560_to_1130 = options.local_build_560_to_1130});
    if (!land) {
        return std::unexpected(land.error());
    }

    art.land = std::move(*land);
    art.land.border_colours = {art.ui.at(UI_BORDER_EVEN), art.ui.at(UI_BORDER_ODD)};

    // The aim arrows, in the sprites' bank.
    for (std::size_t sector = 0; sector < AIM_ARROW_COUNT; ++sector) {
        art.aim_arrows.at(sector) = load_picture(files.gfx, std::format("arrow{:02}.img", sector), art.banks.sprites);
    }

    // Two steps of the loading of the game's own.
    for (std::int32_t own = 0; own < OWN_STEPS; ++own) {
        if (step) {
            step();
        }
    }

    if (auto table = register_sprite_table(*art.sprites, assets::gfx_sprites(), files.gfx, art.banks.sprites, 0, step);
        !table) {
        return std::unexpected(table.error());
    }

    if (auto table = register_sprite_table(*art.sprites, assets::bungee_sprites(), files.gfx, art.banks.sprites,
                                           assets::bungee_frame_limit(options.logic_version), step);
        !table) {
        return std::unexpected(table.error());
    }

    if (auto table =
            register_sprite_table(*art.sprites, assets::water_sprites(), files.water, art.banks.water, 0, step);
        !table) {
        return std::unexpected(table.error());
    }

    // The sky's budget counts the landscape's bank before back.spr and
    // debris.spr.
    const std::size_t landscape_used = art.banks.landscape.added().size();

    if (art.land.level_art) {
        if (auto back =
                register_surface_sprite(*art.sprites, THEME_BACK, *files.level, "back.spr", art.banks.landscape);
            !back) {
            return std::unexpected(back.error());
        }

        if (auto debris = register_static_sprite(*art.sprites, assets::DEBRIS_SPRITE, *files.level, "debris.spr",
                                                 art.banks.landscape);
            !debris) {
            return std::unexpected(debris.error());
        }
    }

    if (auto layer = register_surface_sprite(*art.sprites, WATER_LAYER, files.water, R"(layer\layer.spr|layer.spr)",
                                             art.banks.water);
        !layer) {
        return std::unexpected(layer.error());
    }

    art.sky = build_sky_gradient(files.level, art.banks.landscape, landscape_used, art.land.land.art.height);
    const auto fill = load_picture(files.water, "fill.img", art.banks.water);
    if (!fill) {
        return std::unexpected(MatchArtProblem::FILL_MISSING);
    }

    art.water_colour = fill->pixel(0, 0);
    art.panel = load_panel_art(files.gfx, art.banks.sprites, options.logic_version);

    for (std::size_t team = 0; team < files.teams.size(); ++team) {
        art.flags.at(team) =
            team_flag(files.teams[team], art.banks.sprites, static_cast<std::uint8_t>(art.ui.at(UI_FLAG_BORDER)));
    }

    for (std::size_t team = 0; team < files.teams.size(); ++team) {
        art.graves.at(team) = team_grave(files.teams[team], art.banks.sprites, art.banks.water, art.water_colour);
    }

    if (!options.headless) {
        art.blend = build_blend_tables(
            {.sprites = art.banks.sprites, .water = art.banks.water, .landscape = art.banks.landscape},
            options.red_weight);
    }

    for (const assets::PaletteRegistry* bank : {&art.banks.sprites, &art.banks.water, &art.banks.landscape}) {
        set_palette(art.palette, *bank, bank_colours(*bank));
    }

    return art;
}

}  // namespace wh::renderer
