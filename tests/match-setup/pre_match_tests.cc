// SPDX-License-Identifier: GPL-3.0-or-later
// The pre-match from a replay's header alone against S0 of the setup
// recordings (the recordings dataset's setup/): what WA.exe's replay reader
// left under /play (mode 4) after the land, the map's border and the teams'
// flags. Each step was checked inside WA.exe on every replay in mode 3.
#include <wh/assets/maps/map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/recording/recording.hh>
#include <wh/sim/setup/prepare_settings.hh>
#include <wh/sim/setup/settings_finish.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/installed_schemes.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <span>

namespace recording = wh::sim::recording;
namespace setup = wh::sim::setup;
namespace wagame = wh::protocol::wagame;

namespace {

// The replay reader clears the block up to the local player; above it the
// setup compares the replay reader's own fields and the local player
// (docs/design/setup.md, 6.7).
constexpr std::size_t CLEARED = 0xD9DC;

struct Range {
    std::size_t begin;
    std::size_t end;
};

constexpr std::array<Range, 4> NAMED_ABOVE{{
    {0xD9DC, 0xD9DE},  // the local player
    {0xDADC, 0xDB09},  // the map descriptor and the playback flag
    {0xDB0A, 0xDB0D},  // online, its copy, the peers
    {0xDB10, 0xDB1C},  // the formats and the build
}};

}  // namespace

TEST_CASE("the pre-match from a replay's header equals S0 of every setup recording", "[pre-match][dataset]") {
    std::size_t compared = 0;

    for (const auto& path : wh::sim::testing::recordings_in(wh::testing::recordings() / "setup")) {
        const auto bytes = wh::sim::testing::file_bytes(path);
        if (wh::sim::testing::pointer_file(bytes)) {
            continue;
        }

        INFO(path.filename().string());
        const auto decoded = recording::decode(bytes);
        REQUIRE(decoded.has_value());
        const recording::Recording& match = decoded.value();
        REQUIRE(match.replay.has_value());
        REQUIRE(match.worker.has_value());
        const recording::ReplaySource& replay = match.replay.value();
        const recording::WorkerCheckpoint& worker = match.worker.value();

        const auto header = wagame::parse_header(replay.header_chunk, replay.container_format);
        REQUIRE(header.has_value());
        auto request =
            wh::match_setup::request_from_header(header.value(), match.host, wh::testing::installed_builtin_schemes());
        REQUIRE(request.has_value());
        // The map descriptor: a theme file's kind, its first dword.
        REQUIRE(replay.map_block.size() >= 4);
        std::int32_t kind = 0;
        std::memcpy(&kind, replay.map_block.data(), sizeof kind);
        request->map.descriptor_kind = static_cast<wh::sim::MapKind>(kind);
        REQUIRE(kind > 0);

        auto prepared = setup::prepare_settings(request.value());
        REQUIRE(prepared.has_value());
        const auto map = wh::assets::read_thm(replay.map_block);
        REQUIRE(map.has_value());
        setup::finish_settings({.indestructible_border = map->header.no_indestructible_border == 0}, prepared.value());

        const auto ours = std::as_bytes(std::span(&prepared->settings, 1));
        REQUIRE(worker.settings.size() == ours.size());
        const auto check = [&](std::size_t begin, std::size_t end) {
            for (std::size_t offset = begin; offset < end; ++offset) {
                INFO(std::format("block {:#06x}", offset));
                REQUIRE(worker.settings[offset] == std::to_integer<std::uint8_t>(ours[offset]));
            }
        };
        check(0, CLEARED);

        for (const Range& range : NAMED_ABOVE) {
            check(range.begin, range.end);
        }

        CHECK(worker.scheme == prepared->scheme);
        CHECK(worker.rolling_seed == prepared->rolling_seed);
        ++compared;
    }

    if (compared == 0) {
        SKIP("the replay recordings are pointer files, not their content");
    }

    CHECK(compared == 8);
}
