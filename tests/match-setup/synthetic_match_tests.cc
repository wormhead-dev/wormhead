// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup's land and match on a game folder these tests write
// (support/synthetic_game.hh): build_land from a theme's archive for each
// kind of map, read_land_facts on files that do not read, and
// set_up_match from an offline request through every stage and every stop.
// The installed game's matches are compared with WA.exe's in
// match_setup_tests.cc.
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/match_land.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/sim/checksum/match_checksum.hh>

#include <support/builtin_schemes_program.hh>
#include <support/synthetic_game.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace assets = wh::assets;
using wh::match_setup::test::ArchiveRecord;
using wh::match_setup::test::Bytes;
using wh::match_setup::test::SyntheticGame;
using wh::sim::setup::SetupBlocker;

namespace {

constexpr std::uint32_t SNOW = 21;

// A PNG map of the snow theme: earth below row 300.
assets::ThmFile png_map() {
    assets::MapPicture picture;
    picture.width = 640;
    picture.height = 400;
    picture.palette[1] = {110, 70, 30};
    picture.palette_count = 2;
    picture.pixels.assign(std::size_t{640} * 400, 0);
    std::fill(picture.pixels.begin() + std::ptrdiff_t{300} * 640, picture.pixels.end(), std::uint8_t{1});
    assets::ThmFile map;
    map.type = assets::ThmType::PNG;
    map.header = assets::MapHeader{.seed = 0x1234,
                                   .object_seed = 99,
                                   .cavern = 1,
                                   .variant = -1,
                                   .no_indestructible_border = 0,
                                   .objects_percent = 0,
                                   .bridges_percent = 0,
                                   .water_percent = 5,
                                   .terrain_word = SNOW,
                                   .reserved = 0,
                                   .spawn_quota = 18};
    map.picture = std::move(picture);
    return map;
}

// A map library picture: earth below row 300.
Bytes named_picture() {
    return assets::test::img_file(640, 400, {{110, 70, 30}, {1, 2, 3}},
                                  [](std::uint16_t, std::uint16_t y) { return static_cast<std::uint8_t>(y >= 300); });
}

// Every generated theme's archive, so a seeded map finds whichever it rolls.
void install_generated_themes(const SyntheticGame& game) {
    for (std::uint32_t terrain = 0; terrain < 29; ++terrain) {
        game.archive(assets::land_level_archive_path(assets::ThmType::GENERATED, terrain).value(),
                     assets::test::terrain_records());
    }
}

// A game folder with the primary archive `gfx`, the water archive, every
// generated theme's archive and the named maps' theme with the picture of
// "Test".
void install(const SyntheticGame& game, const std::vector<ArchiveRecord>& gfx) {
    game.archive("DATA\\Gfx\\Gfx.dir", gfx);
    game.archive("DATA\\Gfx\\Water.dir", {});
    install_generated_themes(game);
    game.archive(assets::named_map_theme_directory() + "\\Level.dir", assets::test::level_records());
    game.write(assets::named_map_path("Test"), named_picture());
    game.write(assets::named_map_path("Junk"), named_picture());
}

// An offline match of two teams on a generated map of theme 3.
wh::match_setup::LiveRequest offline_match() {
    wh::match_setup::LiveChoices choices;
    const assets::SchemeBody intermediate = wh::assets::test::made_builtin_schemes().load(2);
    std::ranges::copy(intermediate.bytes, choices.scheme.begin());
    choices.builtin_scheme = 2;

    for (std::int8_t alliance = 0; alliance < 2; ++alliance) {
        assets::Team team;
        team.name = assets::make_team_name(std::format("Team {}", alliance));

        for (std::size_t worm = 0; worm < team.worm_names.size(); ++worm) {
            team.worm_names[worm] = assets::make_team_name(std::format("Worm {}", worm));
        }

        choices.teams.push_back(
            {.team = team, .store_index = alliance, .alliance = alliance, .worm_count = 2, .handicap = 0});
    }

    choices.map_thm = {2, 0, 0, 0};
    assets::MapHeader header;
    header.seed = 1234;
    header.object_seed = 5678;
    header.terrain_word = 3;
    const auto bytes = assets::write_map_header(header);
    choices.map_thm.insert(choices.map_thm.end(), bytes.begin(), bytes.end());
    choices.rolling_seed = 0xDEADBEEF;
    auto request = wh::match_setup::live_request(choices, wh::assets::test::made_builtin_schemes());
    REQUIRE(request.has_value());
    return std::move(request).value();
}

wh::sim::setup::SetupStop stop_of(const wh::sim::setup::MatchRequest& request, const assets::LandSource& source,
                                  const SyntheticGame& game) {
    const auto set_up = wh::match_setup::set_up_match(request, source, game.folder(), wh::match_setup::GfxArchive::GFX);
    REQUIRE_FALSE(set_up.has_value());
    return set_up.error();
}

// land.dat of a 64 x 8 map with one spawn point, its art in place.
std::vector<std::uint8_t> small_land_dat() {
    assets::PaletteRegistry registry(1, 255);
    assets::Land land;
    land.border = 1;
    land.water_bottom_percent = 5;
    land.spawn_points = {{.x = 10, .y = 20}};
    const auto blank = [](std::uint8_t bits) {
        assets::Image picture;
        picture.bits_per_pixel = bits;
        picture.flags = bits;
        picture.width = 64;
        picture.height = 8;
        picture.stride = ((bits * std::size_t{64} + 7) / 8 + 3) & ~std::size_t{3};
        picture.pixels.assign(picture.stride * 8 + assets::IMAGE_SLACK, 0);
        return picture;
    };
    land.art = blank(8);
    land.collision = blank(1);
    land.mask = blank(1);
    land.art.pixels[0] = registry.find_or_add(assets::Rgb{.red = 1, .green = 2, .blue = 3}).value();
    land.theme_directory = "Data\\Level\\Snow";
    land.water_directory = "Data\\water\\blue";
    return assets::write_land(land, registry).value();
}

std::uint32_t u32_at(const std::vector<std::uint8_t>& bytes, std::size_t at) {
    return static_cast<std::uint32_t>(bytes[at]) | static_cast<std::uint32_t>(bytes[at + 1]) << 8 |
           static_cast<std::uint32_t>(bytes[at + 2]) << 16 | static_cast<std::uint32_t>(bytes[at + 3]) << 24;
}

}  // namespace

TEST_CASE("a map's land is built from its theme's archive in the game folder", "[setup][land]") {
    const SyntheticGame game;
    install(game, {});
    const auto read_back = [](const wh::match_setup::BuiltLand& built) {
        CHECK(built.read == wh::match_setup::read_land_facts(built.land_dat).value());
    };

    // A theme file's map: its border flag goes to the settings.
    const assets::ThmFile png = png_map();
    game.archive(assets::land_level_archive_path(assets::ThmType::PNG, SNOW).value(), assets::test::level_records());
    const auto built = wh::match_setup::build_land(png, {}, game.folder());
    REQUIRE(built.has_value());
    const assets::DirArchive level = assets::test::level_archive();
    CHECK(built.value().land_dat == assets::build_land_file(png, {}, {.level = level}).value());
    read_back(built.value());
    CHECK(built.value().map == wh::sim::setup::MapChoice{.indestructible_border = true});
    assets::ThmFile bordered = png;
    bordered.header.no_indestructible_border = 1;
    CHECK(wh::match_setup::build_land(bordered, {}, game.folder()).value().map ==
          wh::sim::setup::MapChoice{.indestructible_border = false});

    // A seeded map and a named one store no map choice.
    const auto seeded =
        wh::match_setup::build_land(assets::SeededMap{.rolling_seed = 77, .logic_version = 500}, {}, game.folder());
    REQUIRE(seeded.has_value());
    read_back(seeded.value());
    CHECK_FALSE(seeded.value().map.has_value());
    const auto named = wh::match_setup::build_land(
        assets::NamedMap{.name = "Test", .picture = named_picture(), .rolling_seed = 0x1234}, {}, game.folder());
    REQUIRE(named.has_value());
    CHECK_FALSE(named.value().map.has_value());
}

TEST_CASE("a land the folder or the builder cannot give stops the setup", "[setup][land]") {
    const SyntheticGame game;
    const auto stop = [&](const assets::LandSource& source) {
        const auto built = wh::match_setup::build_land(source, {}, game.folder());
        REQUIRE_FALSE(built.has_value());
        return built.error();
    };
    // A theme past the 29 has no archive.
    assets::ThmFile far = png_map();
    far.type = assets::ThmType::GENERATED;
    far.header.terrain_word = 29;
    CHECK(stop(far).detail.contains("past the 29"));
    // The theme's archive is missing, then not an archive.
    CHECK(stop(png_map()).detail.contains("does not open"));
    const std::string path = assets::land_level_archive_path(assets::ThmType::PNG, SNOW).value();
    game.write(path, {1, 2, 3});
    CHECK(stop(png_map()).detail.contains("does not open"));
    // The builder refuses: a drawn map, a PNG map without its picture.
    game.archive(path, assets::test::level_records());
    assets::ThmFile drawn = png_map();
    drawn.type = assets::ThmType::DRAWN;
    game.archive(assets::land_level_archive_path(assets::ThmType::DRAWN, SNOW).value(), assets::test::level_records());
    CHECK(stop(drawn).blocker == SetupBlocker::DRAWN_MAP);
    assets::ThmFile no_picture = png_map();
    no_picture.picture.reset();
    const auto refused = stop(no_picture);
    CHECK(refused.blocker == SetupBlocker::UNPORTED);
    CHECK(refused.detail.contains("refuses the map"));
}

TEST_CASE("land.dat without a 1-bit collision mask has none; one whose art does not read stops", "[setup][land]") {
    const auto unreadable = [](const std::vector<std::uint8_t>& file) {
        const auto refused = wh::match_setup::read_land_facts(file);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().blocker == SetupBlocker::UNPORTED);
    };
    const std::vector<std::uint8_t> small = small_land_dat();
    const std::size_t at = 32 + std::size_t{8} * u32_at(small, 28);
    // A collision mask that is not 1-bit is none (WA.exe keeps none).
    const std::size_t art_end = at + u32_at(small, at + 4);
    const std::size_t collision_end = art_end + u32_at(small, art_end + 4);
    std::vector<std::uint8_t> eight_bit(small.begin(), small.begin() + static_cast<std::ptrdiff_t>(art_end));
    eight_bit.insert(eight_bit.end(), small.begin() + static_cast<std::ptrdiff_t>(at),
                     small.begin() + static_cast<std::ptrdiff_t>(art_end));
    eight_bit.insert(eight_bit.end(), small.begin() + static_cast<std::ptrdiff_t>(collision_end), small.end());
    const auto no_collision = wh::match_setup::read_land_facts(eight_bit);
    REQUIRE(no_collision.has_value());
    CHECK(no_collision.value().facts.collision == wh::sim::CollisionMask{});
    CHECK(no_collision.value().facts.width == 64);
    // Art that does not read, and a header cut short.
    std::vector<std::uint8_t> spoilt_art = small;
    spoilt_art[at] = 'X';
    unreadable(spoilt_art);
    unreadable({1, 2, 3});
}

TEST_CASE("an offline match sets up from the game folder through every stage", "[setup][match]") {
    const SyntheticGame game;
    install(game, wh::match_setup::test::gfx_records());
    const wh::match_setup::LiveRequest offline = offline_match();
    wh::match_setup::SetupTrace trace;
    const auto set_up = wh::match_setup::set_up_match(offline.request, offline.land, game.folder(),
                                                      wh::match_setup::GfxArchive::GFX, &trace);
    REQUIRE(set_up.has_value());
    REQUIRE(set_up.value().built != nullptr);
    CHECK(set_up.value().start_checksum == wh::sim::match_checksum(set_up.value().built->state));
    CHECK(trace.prepared != nullptr);
    REQUIRE(trace.land != nullptr);
    CHECK(set_up.value().land_dat == trace.land->land_dat);
    CHECK_FALSE(set_up.value().land_dat.empty());
    CHECK(trace.launched != nullptr);
    CHECK(trace.world != nullptr);
    CHECK(trace.finalized != nullptr);

    // Without a trace, and from a seeded map or the map library's "Test"
    // and "Junk", a cavern.
    for (const assets::LandSource& source :
         {assets::LandSource{assets::SeededMap{}},
          assets::LandSource{assets::NamedMap{.name = "Test", .picture = {}, .rolling_seed = 0}},
          assets::LandSource{assets::NamedMap{.name = "Junk", .picture = {}, .rolling_seed = 0}}}) {
        const auto other =
            wh::match_setup::set_up_match(offline.request, source, game.folder(), wh::match_setup::GfxArchive::GFX);
        REQUIRE(other.has_value());
        CHECK(other.value().start_checksum == wh::sim::match_checksum(other.value().built->state));
    }
}

TEST_CASE("the land alone is the land the whole setup builds", "[setup][match]") {
    const SyntheticGame game;
    install(game, wh::match_setup::test::gfx_records());
    const wh::match_setup::LiveRequest offline = offline_match();
    for (const assets::LandSource& source :
         {offline.land, assets::LandSource{assets::SeededMap{}},
          assets::LandSource{assets::NamedMap{.name = "Junk", .picture = {}, .rolling_seed = 0}}}) {
        wh::match_setup::SetupTrace trace;
        REQUIRE(wh::match_setup::set_up_match(offline.request, source, game.folder(), wh::match_setup::GfxArchive::GFX,
                                              &trace)
                    .has_value());
        REQUIRE(trace.land != nullptr);
        CHECK(wh::match_setup::set_up_land(offline.request, source, game.folder()) == *trace.land);
    }

    // It stops where the pre-match or the land does.
    wh::sim::setup::MatchRequest strong = offline.request;
    strong.logic_version = 29;
    strong.scheme[0x25] = 0x40;
    CHECK(wh::match_setup::set_up_land(strong, offline.land, game.folder()).error().blocker == SetupBlocker::UNPORTED);
    CHECK(wh::match_setup::set_up_land(
              offline.request, assets::NamedMap{.name = "Other", .picture = {}, .rolling_seed = 0}, game.folder())
              .error()
              .blocker == SetupBlocker::NAMED_MAP);
}

TEST_CASE("each stage of the setup stops it with its own reason", "[setup][match]") {
    const wh::match_setup::LiveRequest offline = offline_match();
    using wh::match_setup::test::without_record;
    // The game data's four errors.
    const auto data_stop = [&](const std::vector<ArchiveRecord>& gfx) {
        const SyntheticGame game;
        install(game, gfx);
        return stop_of(offline.request, offline.land, game).detail;
    };
    std::vector<ArchiveRecord> spoilt_sprite = wh::match_setup::test::gfx_records();
    spoilt_sprite.push_back({"cdrom.spr", {1, 2, 3}});
    CHECK(data_stop(spoilt_sprite).contains("sprite"));
    CHECK(data_stop(without_record(wh::match_setup::test::gfx_records(), "masks.img")).contains("masks.img"));
    CHECK(data_stop(without_record(wh::match_setup::test::gfx_records(), "stopsign.img")).contains("stopsign.img"));
    {
        const SyntheticGame game;
        install(game, {});
        game.write("DATA\\Gfx\\Gfx.dir", {1, 2, 3});
        CHECK(stop_of(offline.request, offline.land, game).detail.contains("does not open"));
    }

    const SyntheticGame game;
    install(game, wh::match_setup::test::gfx_records());
    // The named map's picture is not in the library.
    CHECK(stop_of(offline.request, assets::NamedMap{.name = "Other", .picture = {}, .rolling_seed = 0}, game).blocker ==
          SetupBlocker::NAMED_MAP);
    // A land whose theme's archive is missing.
    const SyntheticGame bare;
    bare.archive("DATA\\Gfx\\Gfx.dir", wh::match_setup::test::gfx_records());
    CHECK(stop_of(offline.request, offline.land, bare).detail.contains("does not open"));
    // The pre-match: a weapon strength past logic 29's tables.
    wh::sim::setup::MatchRequest strong = offline.request;
    strong.logic_version = 29;
    strong.scheme[0x25] = 0x40;
    CHECK(stop_of(strong, offline.land, game).blocker == SetupBlocker::UNPORTED);
    // The world: logic version -2's legacy object; the objects: a stream
    // layout older than wh-sim reads.
    wh::sim::setup::MatchRequest legacy = offline.request;
    legacy.logic_version = -2;
    CHECK(stop_of(legacy, offline.land, game).blocker == SetupBlocker::LEGACY_MANAGER);
    wh::sim::setup::MatchRequest older = offline.request;
    older.logic_version = -3;
    CHECK(stop_of(older, offline.land, game).blocker == SetupBlocker::STREAM_LAYOUT);
}

TEST_CASE("an image landscape's seed comes from its ImgHoles table, or is the random one", "[setup][live request]") {
    const SyntheticGame game;
    game.write(assets::imgholes_path("Test"), std::vector<std::uint8_t>(1840, 18));
    CHECK(wh::match_setup::named_map_seed(game.folder(), "Test", 0x12345678) == 0xDED5DA3D);
    CHECK(wh::match_setup::named_map_seed(game.folder(), "Other", 42) == 42);
    // A map block of a kind past the numbered ones is its kind and seed.
    wh::sim::setup::MatchRequest::MapRequest map;
    map.descriptor_kind = static_cast<wh::sim::MapKind>(-5);
    map.seed = 9;
    CHECK(wh::match_setup::recorded_map_block(map) == std::vector<std::uint8_t>{0xFB, 0xFF, 0xFF, 0xFF, 9, 0, 0, 0});
    CHECK(game.folder().root().filename().string().starts_with("wh-match-setup-tests-"));
}
