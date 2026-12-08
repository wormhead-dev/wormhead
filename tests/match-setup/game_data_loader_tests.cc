// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::load_game_data on the installed game (WA_GAME_DIR, not on
// CI): the game data it builds must equal WA.exe's tables in every recording of
// the recordings dataset (WH_RECORDINGS_DIR), which WA.exe built itself.
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/sprites/glyph_timings.hh>
#include <wh/match_setup/game_data_loader.hh>
#include <wh/sim/recording/recording.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <string>
#include <utility>

namespace recording = wh::sim::recording;
using wh::filesystem::GameFolder;
using wh::match_setup::GfxArchive;

TEST_CASE("the game data equals WA.exe's tables in every recording", "[setup][game data]") {
    const GameFolder folder(WA_GAME_DIR);
    if (!folder.read("DATA\\Gfx\\Gfx.dir")) {
        SKIP("no installed game in " WA_GAME_DIR);
    }

    std::size_t compared = 0;

    for (const std::filesystem::path& directory : {wh::testing::recordings(), wh::testing::recordings() / "setup"}) {
        for (const auto& path : wh::sim::testing::recordings_in(directory)) {
            const auto bytes = wh::sim::testing::file_bytes(path);
            if (wh::sim::testing::pointer_file(bytes)) {
                continue;
            }

            const auto decoded = recording::decode(bytes);
            REQUIRE(decoded.has_value());
            const recording::Recording& match = decoded.value();
            REQUIRE(match.launch_settings.size() > 0xD77B);
            const auto& block = match.launch_settings;
            const auto version = static_cast<std::int32_t>(
                static_cast<std::uint32_t>(block[0xD778]) | static_cast<std::uint32_t>(block[0xD779]) << 8 |
                static_cast<std::uint32_t>(block[0xD77A]) << 16 | static_cast<std::uint32_t>(block[0xD77B]) << 24);
            // Whether the land takes its art from its theme is the land's to say
            // (the glue decides it); here the recording tells, and the theme
            // comes from the replay's map or the parity fixture's land.
            std::string level;

            if (match.glyphs[wh::assets::DEBRIS_SPRITE]) {
                if (match.replay.has_value()) {
                    const auto read = wh::assets::read_thm(match.replay.value().map_block);
                    REQUIRE(read.has_value());
                    const auto& map = read.value();
                    level = wh::assets::land_theme_directory(map.type, map.header.terrain().index).value();
                } else {
                    level = "Data\\Level\\Snow";  // the parity fixture's land
                }
            }

            // The recordings were made with Gfx.dir; the display's other two
            // archives give the same tables.
            for (const auto& [archive, name] : {std::pair{GfxArchive::GFX, "Gfx"}, std::pair{GfxArchive::GFX0, "Gfx0"},
                                                std::pair{GfxArchive::GFX1, "Gfx1"}}) {
                const auto loaded = wh::match_setup::load_game_data(folder, archive, level, version);
                REQUIRE(loaded.has_value());
                const auto& data = loaded.value();
                for (std::size_t id = 0; id < data.glyphs.size(); ++id) {
                    INFO(std::format("{} {} sprite {}", path.filename().string(), name, id));
                    CHECK(data.glyphs[id] == match.glyphs[id]);
                }

                // Subtype 1 is the landscape's, which the setup adds.
                for (std::size_t subtype = 0; subtype < data.shapes.size(); ++subtype) {
                    if (subtype == wh::sim::LANDSCAPE_SHAPE) {
                        continue;
                    }

                    INFO(std::format("{} {} shape {}", path.filename().string(), name, subtype));
                    CHECK(data.shapes[subtype] == match.shapes[subtype]);
                }

                // From format 6 the recording has the pictures landed as
                // landscape too.
                if (std::ranges::any_of(match.arrow_images, [](const auto& image) { return image.has_value(); })) {
                    INFO(std::format("{} {} pictures", path.filename().string(), name));
                    CHECK(data.target_images == match.target_images);
                    CHECK(data.arrow_images == match.arrow_images);
                }
            }

            ++compared;
        }
    }

    CHECK(compared == 35);
}
