// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/replays/replay_map.hh>

#include <support/builtin_schemes_program.hh>
#include <support/installed_schemes.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>

#ifndef WH_PROTOCOL_DATASET_DIR
#error "WH_PROTOCOL_DATASET_DIR must name the repository's recordings"
#endif

namespace {

using wh::game::MAP_PICTURE_HEIGHT;
using wh::game::MAP_PICTURE_WIDTH;
using wh::game::MapPicture;
using wh::game::read_replay_map;
using wh::match_setup::test::SyntheticGame;
using wh::testing::TempFolder;

// An offline match on a map of 1920 x 696, whose land above the water takes
// the columns from 32 to 446 of the picture, in the middle.
const std::filesystem::path RECORDING = WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame";
constexpr std::int32_t LAND_LEFT = 32;
constexpr std::int32_t LAND_RIGHT = 446;
constexpr std::uint8_t OPAQUE = 0xFF;
constexpr std::size_t RGBA = 4;
// The most a file read whole may hold.
constexpr std::uintmax_t MOST_FILE_BYTES = std::uintmax_t{128} * 1024 * 1024;
constexpr std::uintmax_t GROWN_BYTES = std::uintmax_t{1024} * 1024;

std::array<std::uint8_t, 4> at(const MapPicture& picture, std::int32_t x, std::int32_t y) {
    const std::size_t index =
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(x)) * RGBA;
    return {picture.rgba[index], picture.rgba[index + 1], picture.rgba[index + 2], picture.rgba[index + 3]};
}

}  // namespace

TEST_CASE("a recording's map picture is its land above the water, scaled down to fit, standing on the picture's foot",
          "[game]") {
    SyntheticGame game;
    wh::testing::install_match_files(game);
    const MapPicture picture =
        read_replay_map(RECORDING, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()))
            .value();

    CHECK(picture.width == MAP_PICTURE_WIDTH);
    CHECK(picture.height == MAP_PICTURE_HEIGHT);
    REQUIRE(picture.rgba.size() == static_cast<std::size_t>(picture.width * picture.height) * RGBA);

    constexpr std::array<std::uint8_t, 4> CLEAR{};
    std::int32_t left = picture.width;
    std::int32_t right = 0;
    std::size_t sky = 0;
    std::size_t land = 0;
    std::size_t foot = 0;
    for (std::int32_t y = 0; y < picture.height; ++y) {
        for (std::int32_t x = 0; x < picture.width; ++x) {
            const auto pixel = at(picture, x, y);
            if (pixel == CLEAR) {
                ++sky;
                continue;
            }

            left = std::min(left, x);
            right = std::max(right, x + 1);
            land += pixel[3] == OPAQUE ? 1U : 0U;
            foot += y == picture.height - 1 ? 1U : 0U;
        }
    }

    CHECK(left == LAND_LEFT);
    CHECK(right == LAND_RIGHT);
    CHECK(sky > 0);
    CHECK(land > 0);
    // The land under the water is cut away, so the land above it meets the
    // picture's foot.
    CHECK(foot > 0);
    for (std::int32_t x = 0; x < picture.width; ++x) {
        CHECK(at(picture, x, 0) == CLEAR);
    }

    CHECK(read_replay_map(RECORDING, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root())) ==
          picture);
}

TEST_CASE("a recording has no map picture when it or its map can't be read", "[game]") {
    const TempFolder temp("wh-app-game-map");
    SyntheticGame game;
    wh::testing::install_match_files(game);

    CHECK_FALSE(read_replay_map(temp.root() / "missing.WAgame", game.folder().root(),
                                wh::testing::folder_builtin_schemes(game.folder().root())));

    const std::filesystem::path junk = temp.root() / "junk.WAgame";
    std::ofstream(junk, std::ios::binary) << "not a recording";
    CHECK_FALSE(read_replay_map(junk, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root())));

    // A folder without the game's theme files builds no land.
    CHECK_FALSE(read_replay_map(RECORDING, temp.root(), wh::assets::test::made_builtin_schemes()));

    // A file too big to be a recording isn't read: the recording, grown
    // past the most a file read whole may hold. Grown less, its map builds.
    const std::filesystem::path grown = temp.root() / "grown.WAgame";
    std::filesystem::copy_file(RECORDING, grown);
    std::filesystem::resize_file(grown, std::filesystem::file_size(grown) + GROWN_BYTES);
    CHECK(read_replay_map(grown, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root())));
    std::filesystem::resize_file(grown, MOST_FILE_BYTES + 1);
    CHECK_FALSE(
        read_replay_map(grown, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root())));
}
