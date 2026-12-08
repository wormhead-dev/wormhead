// SPDX-License-Identifier: GPL-3.0-or-later
// Checks a WA game folder with wh-assets: every .dir archive under DATA
// opens, every sprite and picture record reads, every frame decodes, every
// stored name is found again, and land.dat reads; the 28 HUD fonts of each
// Gfx archive read, take their extensions and the clock glyphs; every .wav
// reads with the match, front-end and stream readers, every file the sound
// tables name exists and every speech bank loads; every scheme reads and
// writes back to the same bytes, and the exported built-ins equal WA.exe's
// resources; every team file reads and writes back to the same bytes; every
// flag and grave picture reads; every theme's objects load and pass the
// placement checks (with a digest of their cell grids to compare with
// tools/level_objects_digest.py); every front-end BMP reads with both
// readers (the files WA.exe never opens excepted by depth), the 13 front-end
// fonts build, the screen palettes hold 256 colours; every 3.8.1 language
// file but the New.txt template reads, and its name reads alone; every saved
// PNG map reads in the editor and, unless it has no map chunk, in a match,
// the .thm files read, every image landscape is a 1920 x 696 picture and
// every ImgHoles table picks a draw; every mission and training file reads
// at WA.exe's attempt counts (and at 127 failed attempts) and its map
// picture exists; WA.exe's file version reads. Prints a line per group and the totals; exits 1 when
// anything fails.
//
//     wh-assets-dataset WA        (or WA/DATA, as before)
#include <wh/assets/dir_archive.hh>
#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/mission.hh>
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/maps/level_objects.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/bmp.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_file.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/program/program_version.hh>
#include <wh/assets/sound/sound_tables.hh>
#include <wh/assets/sound/speech_banks.hh>
#include <wh/assets/sound/wav.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/assets/text/font.hh>
#include <wh/assets/text/frontend_font.hh>
#include <wh/assets/text/hud_fonts.hh>
#include <wh/assets/text/language.hh>
#include <wh/ids/ascii.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <optional>
#include <ostream>
#include <print>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace assets = wh::assets;
namespace ids = wh::ids;

namespace {

constexpr std::uint8_t REGISTRY_FIRST = 1;
constexpr std::uint8_t REGISTRY_LAST = 254;
constexpr std::int32_t LAST_MATCH_TRACK = 13;
constexpr std::string_view COMMON_SPEECH_BANK = "English";
constexpr std::string_view SPEECH_BASE = "Data\\User\\Speech";
// The extensions' ramp colour; any colour shows whether they apply.
constexpr assets::Rgb EXTENSION_COLOUR{255, 255, 255};
// The level generator's registry: indices 1..255.
constexpr std::uint8_t LEVEL_REGISTRY_LAST = 255;
constexpr std::uint64_t FNV_OFFSET = 0xCBF29CE484222325;
constexpr std::uint64_t FNV_PRIME = 0x100000001B3;
// The screen palettes the front end loads by name (docs/formats/assets/frontend_graphics.md 4).
constexpr std::array<std::string_view, 16> SCREEN_PALETTES{
    "graphics\\palettes\\guistarsbluegrad.pal",
    "graphics\\palettes\\MainMenu.pal",
    "graphics\\palettes\\1UpPalette.pal",
    "graphics\\palettes\\netmenu.pal",
    "graphics\\palettes\\HostJoin.pal",
    "graphics\\palettes\\optionsmenu.pal",
    "graphics\\palettes\\gameoptions.pal",
    "graphics\\palettes\\createteam.pal",
    "graphics\\palettes\\MissionStart.pal",
    "graphics\\palettes\\weaponpalette.pal",
    "graphics\\palettes\\MapEditor.pal",
    "graphics\\teaminfo\\palette.pal",
    "graphics\\ServerLobby\\flagsandwormnet.pal",
    "Graphics\\Intro\\SplashPalette.pal",
    "Graphics\\Intro\\team17.pal",
    "Graphics\\Intro\\mps.pal",
};

struct Totals {
    int archives = 0;
    int records = 0;
    int raw_sprites = 0;
    int compressed_sprites = 0;
    int frames = 0;
    int raw_images = 0;
    int compressed_images = 0;
    int other_records = 0;
    int fonts = 0;
    int font_extensions = 0;
    int clock_fonts = 0;
    int wavs = 0;
    int speech_banks = 0;
    int speech_samples = 0;
    int schemes = 0;
    int exported_builtins = 0;
    int team_files = 0;
    int teams = 0;
    int pictures = 0;
    int level_themes = 0;
    int level_objects = 0;
    std::uint64_t level_grid_digest = 0;
    int frontend_bmps = 0;
    int frontend_not_8_bit = 0;
    int frontend_not_paletted = 0;
    int frontend_colour_twice = 0;  // Windows moved pixels to the first entry of their colour
    int frontend_fonts = 0;
    int screen_palettes = 0;
    int language_files = 0;
    int language_strings = 0;
    int png_maps = 0;
    int png_maps_without_chunk = 0;
    int thm_files = 0;
    int image_landscapes = 0;
    int imgholes_tables = 0;
    int mission_files = 0;
    int mission_events = 0;
    int mission_events_at_127 = 0;
    int mission_sequence_steps = 0;
    int failures = 0;

    void fail(const std::string& what) {
        ++failures;
        std::println("FAIL {}", what);
    }
};

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> bytes;
    std::transform(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>(), std::back_inserter(bytes),
                   [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

// The files under `folder` (recursively or not) with one of `extensions`, sorted.
std::vector<std::filesystem::path> files_in(const std::filesystem::path& folder,
                                            std::initializer_list<std::string_view> extensions, bool recursive) {
    std::vector<std::filesystem::path> found;

    if (!std::filesystem::is_directory(folder)) {
        return found;
    }

    const auto take = [&](const std::filesystem::directory_entry& file) {
        const std::string extension = ids::ascii_lowered(file.path().extension().string());
        if (file.is_regular_file() && std::ranges::find(extensions, extension) != extensions.end()) {
            found.push_back(file.path());
        }
    };

    if (recursive) {
        std::ranges::for_each(std::filesystem::recursive_directory_iterator(folder), take);
    } else {
        std::ranges::for_each(std::filesystem::directory_iterator(folder), take);
    }

    std::ranges::sort(found);
    return found;
}

std::uint32_t magic_of(std::span<const std::uint8_t> record) {
    if (record.size() < 4) {
        return 0;
    }

    return record[0] | (std::uint32_t{record[1]} << 8) | (std::uint32_t{record[2]} << 16) |
           (std::uint32_t{record[3]} << 24);
}

// ---------------------------------------------------------------- archives

void check_record(Totals& totals, const assets::DirArchive& archive, const assets::DirArchive::Entry& entry,
                  const std::filesystem::path& path) {
    ++totals.records;
    const auto fail = [&](const std::string& what) {
        totals.fail(std::format("{} {}: {}", path.string(), entry.name, what));
    };

    if (ids::ascii_lowered(entry.name) == entry.name) {
        const auto found = archive.find(entry.name);
        if (!found || found->offset != entry.offset) {
            fail("not found again by name");
        }
    }

    const auto record = archive.record(entry);
    if (!record) {
        fail("record outside the file");
        return;
    }

    assets::PaletteRegistry registry(REGISTRY_FIRST, REGISTRY_LAST);

    switch (magic_of(*record)) {
    case assets::SPRITE_MAGIC: {
        const auto sprite = assets::read_sprite(*record, registry);
        if (!sprite) {
            fail(std::format("sprite error {}", static_cast<int>(sprite.error())));
            return;
        }

        ++(sprite->compressed() ? totals.compressed_sprites : totals.raw_sprites);

        for (std::size_t index = 0; index < sprite->frames().size(); ++index) {
            const auto frame = sprite->frame(index);
            if (!frame) {
                fail(std::format("frame {} error {}", index, static_cast<int>(frame.error())));
            }

            ++totals.frames;
        }

        return;
    }
    case assets::IMAGE_MAGIC: {
        const auto image = assets::read_image(*record, registry, assets::PixelAlignment::DWORD);
        if (!image) {
            fail(std::format("picture error {}", static_cast<int>(image.error())));
            return;
        }

        ++(image->image.compressed() ? totals.compressed_images : totals.raw_images);
        return;
    }
    default:
        ++totals.other_records;
        return;
    }
}

void check_archives(Totals& totals, const std::filesystem::path& data) {
    for (const auto& path : files_in(data, {".dir"}, true)) {
        auto archive = assets::DirArchive::open(read_file(path));
        if (!archive) {
            totals.fail(std::format("{}: archive error {}", path.string(), static_cast<int>(archive.error())));
            continue;
        }

        ++totals.archives;

        for (const auto& entry : archive->entries()) {
            check_record(totals, *archive, entry, path);
        }

        std::println("{}: {} records", path.string(), archive->entries().size());
    }

    const auto land_path = data / "land.dat";
    if (!std::filesystem::exists(land_path)) {
        return;
    }

    assets::PaletteRegistry registry(REGISTRY_FIRST, REGISTRY_LAST);
    const auto land = assets::read_land(read_file(land_path), registry);
    if (land) {
        std::println("{}: {}x{}, {} spawn points, theme {}, water {}", land_path.string(), land->art.width,
                     land->art.height, land->spawn_points.size(), land->theme_directory, land->water_directory);
    } else {
        totals.fail(std::format("{}: land error {}", land_path.string(), static_cast<int>(land.error().error)));
    }
}

// ---------------------------------------------------------------- fonts

// The HUD fonts of one Gfx archive as the match sets them up: one registry,
// fonts 1-28, extensions for 1-23, the clock glyphs of 28.
void check_fonts(Totals& totals, const std::filesystem::path& game, const std::filesystem::path& path) {
    auto archive = assets::DirArchive::open(read_file(path));
    if (!archive) {
        return;
    }

    assets::PaletteRegistry registry(REGISTRY_FIRST, REGISTRY_LAST);
    std::vector<std::pair<std::uint8_t, assets::Font>> fonts;

    for (const assets::HudFontFile& file : assets::hud_font_files()) {
        const auto entry = archive->find(file.file);
        const auto record = entry ? std::optional(archive->record(*entry)) : std::nullopt;
        if (!record || !*record) {
            totals.fail(std::format("{}: {} missing", path.string(), file.file));
            continue;
        }

        auto font = assets::read_font(**record, registry);
        if (!font) {
            totals.fail(std::format("{}: {}: font error {}", path.string(), file.file, static_cast<int>(font.error())));
            continue;
        }

        fonts.emplace_back(file.id, std::move(*font));
        ++totals.fonts;
    }

    const auto charset = assets::hud_font_extension_charset();

    for (auto& [id, font] : fonts) {
        if (const auto extension_file = assets::hud_font_extension_file(id)) {
            const auto extension =
                assets::read_font_extension(read_file(game / *extension_file), font.line_height(), charset);
            const auto extended =
                extension ? assets::extend_font(font, *extension, assets::extension_ramp(registry, EXTENSION_COLOUR))
                          : std::unexpected(extension.error());
            if (extended) {
                ++totals.font_extensions;
            } else {
                totals.fail(std::format("{}: font {} extension error {}", path.string(), id,
                                        static_cast<int>(extended.error())));
            }
        }

        if (id == assets::CLOCK_FONT_ID) {
            if (assets::add_clock_glyphs(font, assets::CLOCK_BACKGROUND_SLOT)) {
                ++totals.clock_fonts;
            } else {
                totals.fail(std::format("{}: no clock glyphs", path.string()));
            }
        }
    }

    std::println("{}: {} fonts, {} colours in the registry", path.string(), fonts.size(), registry.added().size());
}

// ---------------------------------------------------------------- sounds

void check_wavs(Totals& totals, const std::filesystem::path& game) {
    for (const auto& path : files_in(game, {".wav"}, true)) {
        const auto bytes = read_file(path);

        for (const auto reader : {assets::WavReader::MATCH, assets::WavReader::FRONTEND, assets::WavReader::STREAM}) {
            const auto wav = assets::read_wav(bytes, reader);
            if (!wav) {
                totals.fail(std::format("{}: reader {} error {}", path.string(), static_cast<int>(reader),
                                        static_cast<int>(wav.error())));
            }
        }

        ++totals.wavs;
    }

    for (const assets::EffectFile& effect : assets::effect_files()) {
        if (const auto path = assets::effect_path(effect.id); !path || !std::filesystem::exists(game / *path)) {
            totals.fail(std::format("effect {} missing", effect.name));
        }
    }

    for (const assets::FrontendSampleFile& sample : assets::frontend_sample_files()) {
        if (!std::filesystem::exists(game / sample.path)) {
            totals.fail(std::format("front-end sample {} missing", sample.path));
        }
    }

    for (std::int32_t track = 1; track <= LAST_MATCH_TRACK; ++track) {
        const auto file = assets::match_track_file(track);
        if (!file || !std::filesystem::exists(game / "DATA" / "Streams" / *file)) {
            totals.fail(std::format("music track {} missing", track));
        }
    }

    std::println("{} wav files; effect, front-end and music tables resolved", totals.wavs);
}

void check_speech_banks(Totals& totals, const std::filesystem::path& game) {
    const std::filesystem::path folder = game / SPEECH_BASE;
    if (!std::filesystem::is_directory(folder)) {
        return;
    }

    const assets::SpeechBankPlace common{std::string(SPEECH_BASE), std::string(COMMON_SPEECH_BANK)};

    for (const auto& bank : std::filesystem::directory_iterator(folder)) {
        if (!bank.is_directory()) {
            continue;
        }

        const std::array<assets::SpeechBankPlace, 1> team{
            {{std::string(SPEECH_BASE), bank.path().filename().string()}}};
        const auto load = [&](std::string_view path, std::uint16_t) {
            const auto bytes = read_file(game / path);
            return !bytes.empty() && assets::read_wav(bytes, assets::WavReader::MATCH).has_value();
        };
        const auto speech = assets::load_team_speech(team, common, load);
        if (!speech) {
            totals.fail(
                std::format("speech bank {}: error {}", bank.path().string(), static_cast<int>(speech.error())));
            continue;
        }

        ++totals.speech_banks;
        totals.speech_samples += static_cast<int>(speech->samples.size());
    }

    std::println("{} speech banks, {} samples", totals.speech_banks, totals.speech_samples);
}

// ---------------------------------------------------------------- schemes and teams

void check_schemes(Totals& totals, const std::filesystem::path& game) {
    // The exported built-ins are compared with WA.exe's own SCHEMES resources.
    const auto builtins = assets::BuiltinSchemes::read(read_file(game / "WA.exe"));
    if (!builtins) {
        totals.fail(std::format("WA.exe: built-in scheme {} doesn't read", builtins.error().index));
    }

    for (const auto& path : files_in(game / "User" / "Schemes", {".wsc"}, true)) {
        const auto bytes = read_file(path);
        const auto scheme = assets::read_scheme(bytes);
        if (!scheme) {
            totals.fail(std::format("{}: scheme error {}", path.string(), static_cast<int>(scheme.error().error)));
            continue;
        }

        ++totals.schemes;

        if (assets::write_scheme(scheme->body) != bytes) {
            totals.fail(std::format("{}: does not write back to the same bytes", path.string()));
        }

        const std::string name = path.filename().string();

        for (const assets::BuiltinScheme& builtin : assets::builtin_schemes()) {
            if (builtin.export_number == 0 || !name.starts_with(std::format("{{{{{:02}}}}}", builtin.export_number))) {
                continue;
            }

            if (builtins && std::ranges::equal(builtins->file(builtin.index), bytes)) {
                ++totals.exported_builtins;
            } else {
                totals.fail(std::format("{}: differs from WA.exe's resource {}", path.string(), builtin.resource_id));
            }
        }
    }

    std::println("{} schemes, {} exported built-ins equal WA.exe's resources", totals.schemes,
                 totals.exported_builtins);
}

void check_teams(Totals& totals, const std::filesystem::path& game) {
    for (const auto& path : files_in(game / "User" / "Teams", {".wgt"}, false)) {
        const auto bytes = read_file(path);
        const auto read = assets::read_team_file(bytes);
        if (!read) {
            totals.fail(std::format("{}: team file error {} in team {}", path.string(),
                                    static_cast<int>(read.error().error), read.error().team));
            continue;
        }

        ++totals.team_files;
        totals.teams += static_cast<int>(read->file.teams.size());

        if (!read->warnings.empty()) {
            totals.fail(std::format("{}: {} warnings", path.string(), read->warnings.size()));
        }

        if (assets::write_team_file(read->file) != bytes) {
            totals.fail(std::format("{}: does not write back to the same bytes", path.string()));
        }

        for (const assets::Team& team : read->file.teams) {
            if (!assets::check_team(team).empty()) {
                std::println("{}: team '{}' has values the editor cannot make", path.string(),
                             assets::team_text(team.name));
            }
        }
    }

    std::println("{} team files, {} teams", totals.team_files, totals.teams);
}

template <class Read>
void check_pictures(Totals& totals, const std::filesystem::path& folder,
                    std::initializer_list<std::string_view> extensions, Read read) {
    for (const auto& path : files_in(folder, extensions, false)) {
        const auto picture = read(read_file(path));
        if (!picture) {
            totals.fail(std::format("{}: picture error {}", path.string(), static_cast<int>(picture.error())));
        } else {
            ++totals.pictures;
        }
    }
}

// ---------------------------------------------------------------- level objects

template <class Cell>
std::uint64_t fnv_cells(const std::vector<Cell>& cells, std::uint64_t value) {
    for (const Cell cell : cells) {
        value = (value ^ static_cast<std::uint8_t>(cell)) * FNV_PRIME;
    }

    return value;
}

// Every theme with an index.txt: its objects load (the generator's own
// registry range) and pass the placement checks. The digest is FNV-1a 64
// over every object's coverage then fit cells, summed over the themes.
void check_level_objects(Totals& totals, const std::filesystem::path& data) {
    for (const auto& path : files_in(data / "Level", {".dir"}, true)) {
        auto archive = assets::DirArchive::open(read_file(path));
        if (!archive || !archive->find(assets::LEVEL_INDEX_RECORD)) {
            continue;
        }

        assets::PaletteRegistry registry(REGISTRY_FIRST, LEVEL_REGISTRY_LAST);
        const auto objects = assets::read_level_objects(*archive, registry);
        if (!objects) {
            totals.fail(std::format("{}: theme objects error {} at '{}'", path.string(),
                                    static_cast<int>(objects.error().error), objects.error().name));
            continue;
        }

        if (const auto placement = assets::check_object_placement(*objects); !placement) {
            totals.fail(std::format("{}: placement error {}", path.string(), static_cast<int>(placement.error())));
        }

        std::uint64_t digest = FNV_OFFSET;

        for (const assets::LevelObject& object : *objects) {
            digest = fnv_cells(object.cells.fit, fnv_cells(object.cells.coverage, digest));
        }

        totals.level_grid_digest += digest;
        ++totals.level_themes;
        totals.level_objects += static_cast<int>(objects->size());
    }

    std::println("{} themes, {} objects, grid digest {:016x}", totals.level_themes, totals.level_objects,
                 totals.level_grid_digest);
}

// ---------------------------------------------------------------- front end

void check_frontend(Totals& totals, const std::filesystem::path& game) {
    for (const auto& path : files_in(game / "graphics", {".bmp", ".bww"}, true)) {
        const auto bytes = read_file(path);
        const auto windows = assets::read_bmp(bytes, assets::BmpReader::WINDOWS);
        const auto wa = assets::read_bmp(bytes, assets::BmpReader::WA);
        ++totals.frontend_bmps;

        if (!windows && windows.error() == assets::BmpError::NOT_8_BIT) {
            ++totals.frontend_not_8_bit;
        } else if (!windows) {
            totals.fail(std::format("{}: Windows reader error {}", path.string(), static_cast<int>(windows.error())));
        }

        if (!wa && wa.error() == assets::BmpError::NOT_PALETTED) {
            ++totals.frontend_not_paletted;
        } else if (!wa) {
            totals.fail(std::format("{}: WA reader error {}", path.string(), static_cast<int>(wa.error())));
        }

        if (windows && wa) {
            // Windows keeps every pixel's colour, at the first entry of it.
            const bool same_colours =
                std::ranges::equal(windows->pixels, wa->pixels, [&](std::uint8_t ours, std::uint8_t file) {
                    return file < wa->colour_table.size() && windows->colour_table[ours] == wa->colour_table[file];
                });

            if (!same_colours) {
                totals.fail(std::format("{}: the two readers give different colours", path.string()));
            } else if (windows->pixels != wa->pixels) {
                ++totals.frontend_colour_twice;
            }
        }
    }

    for (const assets::FrontendFontSpec& spec : assets::frontend_fonts()) {
        const auto sheet = assets::read_bmp(read_file(game / spec.file), assets::BmpReader::WINDOWS);
        const auto font = sheet ? std::optional(assets::build_game_font(*sheet, spec.font)) : std::nullopt;
        if (font && *font) {
            ++totals.frontend_fonts;
            std::println("{}: average advance {}, height {}, \"Worms Armageddon\" {} wide", spec.file,
                         (*font)->average_advance(), (*font)->max_glyph_height(), (*font)->width("Worms Armageddon"));
        } else {
            totals.fail(std::format("front-end font {} does not build", spec.file));
        }
    }

    for (const std::string_view name : SCREEN_PALETTES) {
        if (assets::read_screen_palette(read_file(game / name))) {
            ++totals.screen_palettes;
        } else {
            totals.fail(std::format("screen palette {} is short", name));
        }
    }

    std::println(
        "{} front-end BMPs ({} not 8-bit, {} not paletted, {} with a colour twice), {} fonts, {} screen "
        "palettes",
        totals.frontend_bmps, totals.frontend_not_8_bit, totals.frontend_not_paletted, totals.frontend_colour_twice,
        totals.frontend_fonts, totals.screen_palettes);
}

// ---------------------------------------------------------------- languages

void check_languages(Totals& totals, const std::filesystem::path& game) {
    for (const std::string_view folder : {assets::LANGUAGE_DATA_FOLDER, assets::LANGUAGE_USER_FOLDER}) {
        for (const auto& path : files_in(game / folder, {".txt"}, false)) {
            const auto bytes = read_file(path);
            const auto file = assets::read_language_file(bytes);
            const bool template_file =
                ids::equal_ignoring_case(path.filename().string(), assets::TEMPLATE_LANGUAGE_FILE);
            if (template_file) {
                if (file || file.error().error != assets::LanguageError::UNEXPECTED_END_OF_FILE) {
                    totals.fail(std::format("{}: the template should end unexpectedly", path.string()));
                }

                continue;
            }

            if (!file) {
                totals.fail(std::format("{}: {}", path.string(), assets::language_error_text(file.error())));
                continue;
            }

            if (assets::read_language_name(bytes) != file->name()) {
                totals.fail(std::format("{}: the name read alone differs", path.string()));
            }

            const assets::LanguageTable table(*file);
            int present = 0;

            for (std::size_t id = 0; id < assets::LANGUAGE_STRING_COUNT; ++id) {
                if (table.find(static_cast<assets::LanguageString>(id))) {
                    ++present;
                }
            }

            if (!table.unknown_keys().empty() || !table.repeated_keys().empty()) {
                totals.fail(std::format("{}: {} unknown and {} repeated keys", path.string(),
                                        table.unknown_keys().size(), table.repeated_keys().size()));
            }

            ++totals.language_files;
            totals.language_strings += present;
            std::println("{}: {} strings, {} notes", path.string(), present, file->notes.size());
        }
    }

    std::println("{} language files, {} strings", totals.language_files, totals.language_strings);
}

// --------------------------------------------------------------------- maps

void check_png_maps(Totals& totals, const std::filesystem::path& game) {
    for (const auto& path : files_in(game / "User" / "SavedLevels", {".png"}, true)) {
        const auto bytes = read_file(path);
        const auto editor = assets::read_map_png(bytes, {.mode = assets::MapReadMode::EDITOR});
        if (!editor) {
            totals.fail(std::format("{}: editor read error {} '{}'", path.string(),
                                    static_cast<int>(editor.error().error), editor.error().png_message));
            continue;
        }

        const auto match = assets::read_map_png(bytes);
        if (!match && match.error().error == assets::MapPngError::MISSING_MAP_CHUNK && !editor->chunk) {
            ++totals.png_maps_without_chunk;
        } else if (!match) {
            totals.fail(std::format("{}: match read error {} '{}'", path.string(),
                                    static_cast<int>(match.error().error), match.error().png_message));
            continue;
        } else if (const auto problem = assets::check_map_header(match->header)) {
            totals.fail(std::format("{}: header problem {}", path.string(), static_cast<int>(*problem)));
        } else if (match->header != editor->header || match->pixels.size() != editor->pixels.size()) {
            totals.fail(std::format("{}: the two modes disagree", path.string()));
        }

        ++totals.png_maps;
        std::println("{}: {}x{}, {} colours, {}", path.filename().string(), editor->width, editor->height,
                     editor->palette_count, match ? "map chunk" : "picture only");
    }

    for (const auto& path : files_in(game / "DATA", {".thm"}, false)) {
        const auto thm = assets::read_thm(read_file(path));
        if (!thm) {
            totals.fail(std::format("{}: thm error {}", path.string(), static_cast<int>(thm.error().error)));
            continue;
        }

        ++totals.thm_files;
        std::println("{}: type {}, terrain {}", path.filename().string(), std::to_underlying(thm->type),
                     assets::terrain_name(thm->header.terrain().index).value_or("?"));
    }

    std::println("{} saved PNG maps ({} without a map chunk), {} .thm files", totals.png_maps,
                 totals.png_maps_without_chunk, totals.thm_files);
}

void check_image_landscapes(Totals& totals, const std::filesystem::path& game) {
    for (const assets::ImageLandscape& landscape : assets::image_landscapes()) {
        const std::filesystem::path path = game / assets::image_landscape_path("DATA", landscape.name);
        if (!std::filesystem::exists(path)) {
            totals.fail(std::format("{}: missing", path.string()));
            continue;
        }

        assets::PaletteRegistry registry(REGISTRY_FIRST, REGISTRY_LAST);
        const auto image = assets::read_image(read_file(path), registry, assets::PixelAlignment::NONE);
        if (!image || image->image.width != assets::CLASSIC_MAP_WIDTH ||
            image->image.height != assets::CLASSIC_MAP_HEIGHT) {
            totals.fail(std::format("{}: not a 1920 x 696 picture", path.string()));
            continue;
        }

        ++totals.image_landscapes;
    }

    for (const auto& path : files_in(game / "DATA" / "ImgHoles", {".bin"}, false)) {
        const auto name = path.stem().string();
        const auto images = assets::image_landscapes();
        const bool known = std::ranges::any_of(
            images, [&name](const assets::ImageLandscape& landscape) { return landscape.name == name; });
        const auto pick = assets::pick_image_map_seed(read_file(path), 0x12345678);
        if (!known || !pick.draw) {
            totals.fail(std::format("{}: {}", path.string(), known ? "no draw" : "not an image landscape"));
            continue;
        }

        ++totals.imgholes_tables;
        std::println("{}: draw {} for 0x12345678, seed {:#010x}", path.filename().string(), *pick.draw, pick.seed);
    }

    std::println("{} image landscapes, {} ImgHoles tables", totals.image_landscapes, totals.imgholes_tables);
}

// ------------------------------------------------------------------ program

void check_program(Totals& totals, const std::filesystem::path& game) {
    const std::filesystem::path path = game / "WA.exe";
    const auto version = assets::program_version(read_file(path));
    if (!version) {
        totals.fail(std::format("{}: version error {}", path.string(), static_cast<int>(version.error())));
        return;
    }

    std::println("WA.exe file version {}.{}.{}.{}", version->major, version->minor, version->build, version->revision);
}

// ----------------------------------------------------------------- missions

void check_missions(Totals& totals, const std::filesystem::path& game) {
    for (const auto& path : files_in(game / "DATA" / "Mission", {".wam"}, false)) {
        const std::string name = ids::ascii_lowered(path.filename().string());
        const auto kind = name.starts_with("training") ? assets::MissionKind::TRAINING : assets::MissionKind::MISSION;
        const std::int32_t attempts = kind == assets::MissionKind::TRAINING ? assets::TRAINING_ATTEMPTS : 0;
        const auto bytes = read_file(path);
        const auto mission = assets::read_mission(bytes, {.kind = kind, .failed_attempts = attempts});
        if (!mission) {
            totals.fail(std::format("{}: mission error {}", path.string(), static_cast<int>(mission.error().error)));
            continue;
        }

        const auto later = assets::read_mission(bytes, {.kind = kind, .failed_attempts = std::max(attempts, 127)});
        if (!later) {
            totals.fail(std::format("{}: mission error {} at 127 attempts", path.string(),
                                    static_cast<int>(later.error().error)));
            continue;
        }

        const auto picture = assets::mission_picture(kind, mission->description_name, 500, false);
        const std::string picture_path = assets::mission_picture_path("DATA", picture);
        if (picture.source == assets::MissionPictureSource::NONE || !std::filesystem::exists(game / picture_path)) {
            totals.fail(std::format("{}: no map picture '{}'", path.string(), picture_path));
        }

        ++totals.mission_files;
        totals.mission_events += static_cast<int>(mission->events.size());
        totals.mission_events_at_127 += static_cast<int>(later->events.size());
        totals.mission_sequence_steps += static_cast<int>(mission->sequence.size());
        std::println("{}: Name {}, {} teams, {} events ({} at 127 attempts), {} sequence steps, {}",
                     path.filename().string(), mission->description_name, mission->teams_in_mission,
                     mission->events.size(), later->events.size(), mission->sequence.size(), picture_path);
    }

    std::println("{} mission files: {} events ({} at 127 attempts), {} sequence steps", totals.mission_files,
                 totals.mission_events, totals.mission_events_at_127, totals.mission_sequence_steps);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::println(std::cerr, "usage: wh-assets-dataset <WA game folder>");
        return 2;
    }

    // "WA/" names the folder "WA" does.
    std::filesystem::path given = argv[1];
    if (given.filename().empty()) {
        given = given.parent_path();
    }

    const std::filesystem::path game = std::filesystem::is_directory(given / "DATA") ? given : given.parent_path();
    const std::filesystem::path data = game / "DATA";

    Totals totals;
    check_archives(totals, data);
    if (totals.archives == 0) {
        totals.fail(std::format("no .dir archive under {}", data.string()));
    }

    for (const char* name : {"Gfx.dir", "Gfx0.dir", "Gfx1.dir"}) {
        if (std::filesystem::exists(data / "Gfx" / name)) {
            check_fonts(totals, game, data / "Gfx" / name);
        }
    }

    check_wavs(totals, game);
    check_speech_banks(totals, game);
    check_schemes(totals, game);
    check_teams(totals, game);
    check_pictures(totals, game / "User" / "Flags", {".bmp"}, &assets::read_flag_picture);
    check_pictures(totals, game / "User" / "Flags" / "Default", {".bmp", ".bww"}, &assets::read_flag_picture);
    check_pictures(totals, data / "User" / "Flags", {".bmp", ".bww"}, &assets::read_flag_picture);
    check_pictures(totals, game / "User" / "Graves", {".bmp"}, &assets::read_grave_picture);
    check_level_objects(totals, data);
    check_frontend(totals, game);
    check_languages(totals, game);
    check_png_maps(totals, game);
    check_image_landscapes(totals, game);
    check_missions(totals, game);
    check_program(totals, game);

    std::println(
        "archives {}, records {}: sprites {} raw + {} compressed ({} frames), pictures {} raw + {} compressed, "
        "other {}; fonts {} ({} extended, {} clocks); wavs {}; speech banks {}; schemes {}; team files {} ({} "
        "teams); flags and graves {}; theme objects {}; front-end BMPs {}, fonts {}; language strings {}; maps {}, "
        "image landscapes {}; missions {}; failures {}",
        totals.archives, totals.records, totals.raw_sprites, totals.compressed_sprites, totals.frames,
        totals.raw_images, totals.compressed_images, totals.other_records, totals.fonts, totals.font_extensions,
        totals.clock_fonts, totals.wavs, totals.speech_banks, totals.schemes, totals.team_files, totals.teams,
        totals.pictures, totals.level_objects, totals.frontend_bmps, totals.frontend_fonts, totals.language_strings,
        totals.png_maps + totals.thm_files, totals.image_landscapes, totals.mission_files, totals.failures);
    return totals.failures == 0 ? 0 : 1;
}
