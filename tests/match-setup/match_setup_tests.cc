// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::set_up_match from a replay's header and map alone, on the
// installed game (WA_GAME_DIR, not on CI), against the setup recordings (the
// recordings dataset's setup/), which WA.exe made playing those replays
// (docs/design/setup.md, 6.6): the land, the settings block the construction
// starts from (S1) and the start checksum, command 9.
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/recording/recording.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/installed_schemes.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>

namespace recording = wh::sim::recording;
using wh::filesystem::GameFolder;
using wh::match_setup::GfxArchive;

namespace {

// The block's parts the setup decides (docs/design/setup.md, 6.7): the replay
// reader clears it up to the local player, and above that come its own
// stores and the local player; the rest is the process's.
struct Range {
    std::size_t begin;
    std::size_t end;
};

constexpr std::array<Range, 5> DECIDED{{
    {0x0000, 0xD9DC},  // cleared by the replay reader
    {0xD9DC, 0xD9DE},  // the local player
    {0xDADC, 0xDB09},  // the map descriptor and the playback flag
    {0xDB0A, 0xDB0D},  // online, its copy, the peers
    {0xDB10, 0xDB1C},  // the formats and the build
}};

// The first offset of `decided` where two blocks differ.
std::optional<std::size_t> first_difference(std::span<const std::uint8_t> ours, std::span<const std::uint8_t> theirs) {
    for (const Range range : DECIDED) {
        for (std::size_t offset = range.begin; offset < range.end; ++offset) {
            if (offset >= ours.size() || offset >= theirs.size() || ours[offset] != theirs[offset]) {
                return offset;
            }
        }
    }

    return std::nullopt;
}

}  // namespace

TEST_CASE("a replay set up from its file gives WA.exe's start checksum", "[setup][replay]") {
    const GameFolder folder(WA_GAME_DIR);
    if (!folder.read("DATA\\Gfx\\Gfx.dir")) {
        SKIP("no installed game in " WA_GAME_DIR);
    }

    std::size_t recordings = 0;
    std::size_t matched = 0;

    for (const auto& path : wh::sim::testing::recordings_in(wh::testing::recordings() / "setup")) {
        const auto bytes = wh::sim::testing::file_bytes(path);
        if (wh::sim::testing::pointer_file(bytes)) {
            continue;
        }

        INFO(path.filename().string());
        ++recordings;
        const auto decoded = recording::decode(bytes);
        REQUIRE(decoded.has_value());
        const recording::Recording& match = decoded.value();
        REQUIRE(match.replay.has_value());
        const recording::ReplaySource& replay = match.replay.value();
        const auto header = wh::protocol::wagame::parse_header(replay.header_chunk, replay.container_format);
        REQUIRE(header.has_value());
        auto request =
            wh::match_setup::request_from_header(header.value(), match.host, wh::testing::installed_builtin_schemes());
        REQUIRE(request.has_value());
        const auto map = wh::match_setup::map_request(replay.map_block);
        REQUIRE(map.has_value());
        request.value().map = map.value();
        const auto source = wh::match_setup::land_source(replay.map_block);
        REQUIRE(source.has_value());

        wh::match_setup::SetupTrace trace;
        const auto set_up =
            wh::match_setup::set_up_match(request.value(), source.value(), folder, GfxArchive::GFX, &trace);
        const std::string outcome = set_up ? std::string("set up") : std::format("stops: {}", set_up.error().detail);
        INFO(outcome);
        REQUIRE(set_up.has_value());
        REQUIRE(trace.land != nullptr);
        REQUIRE(match.land.has_value());
        CHECK(trace.land->read.facts == match.land.value());
        REQUIRE(trace.launched != nullptr);
        const auto launched = std::as_bytes(std::span(&trace.launched->settings, 1));
        const std::span<const std::uint8_t> ours(reinterpret_cast<const std::uint8_t*>(launched.data()),
                                                 launched.size());
        const auto differs = first_difference(ours, match.launch_settings);
        const std::string s1 = differs ? std::format("S1 differs first at {:#06x}", *differs) : std::string("S1 equal");
        INFO(s1);
        CHECK_FALSE(differs.has_value());
        REQUIRE(match.start_checksum.has_value());
        CHECK(set_up.value().start_checksum == match.start_checksum.value());
        ++matched;
    }

    // The eight setup replays, where the folder has their content.
    CHECK(matched == recordings);
    CHECK(recordings <= 8);
}
