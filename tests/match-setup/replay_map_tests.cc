// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::map_request and land_source on the tracked replays and on
// descriptors built here. tests/match-setup builds the land from them on the
// setup recordings.
#include <wh/match_setup/replay_map.hh>
#include <wh/protocol/wagame.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <variant>
#include <vector>

#ifndef WH_PROTOCOL_DATASET_DIR
#error "WH_PROTOCOL_DATASET_DIR must name tests/protocol/dataset"
#endif

using wh::sim::setup::SetupBlocker;

namespace {

std::vector<std::uint8_t> file_bytes(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(in.tellg()));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return bytes;
}

// A descriptor of dwords, then raw bytes.
std::vector<std::uint8_t> descriptor(std::initializer_list<std::uint32_t> dwords,
                                     std::initializer_list<std::uint8_t> bytes = {}) {
    std::vector<std::uint8_t> out;

    for (const std::uint32_t dword : dwords) {
        for (std::size_t byte = 0; byte < 4; ++byte) {
            out.push_back(static_cast<std::uint8_t>(dword >> (8 * byte)));
        }
    }

    out.insert(out.end(), bytes);
    return out;
}

}  // namespace

TEST_CASE("a replay's theme file is its own map", "[replay map]") {
    const auto bytes = file_bytes(std::filesystem::path(WH_PROTOCOL_DATASET_DIR) / "offline-500-short.WAgame");
    const auto file = wh::protocol::wagame::parse(bytes);
    REQUIRE(file.has_value());
    const auto& map = file.value().map_descriptor;
    const auto request = wh::match_setup::map_request(map);
    REQUIRE(request.has_value());
    CHECK(wh::sim::theme_file(request.value().descriptor_kind));
    CHECK(request.value().seed == 0);
    const auto source = wh::match_setup::land_source(map);
    REQUIRE(source.has_value());
    CHECK(std::holds_alternative<wh::assets::ThmFile>(source.value()));
}

TEST_CASE("the descriptor's kinds from 0 down carry a seed, a name or a number", "[replay map]") {
    const auto seeded = wh::match_setup::map_request(descriptor({0xFFFFFFFF, 77}));
    REQUIRE(seeded.has_value());
    CHECK(seeded.value().descriptor_kind == wh::sim::MapKind::SEEDED);
    CHECK(seeded.value().seed == 77);
    const auto seeded_land = wh::match_setup::land_source(descriptor({0xFFFFFFFF, 77}));
    REQUIRE(seeded_land.has_value());
    CHECK(std::holds_alternative<wh::assets::SeededMap>(seeded_land.value()));

    const auto named = wh::match_setup::map_request(descriptor({0xFFFFFFFE, 5}, {'a', 'b'}));
    REQUIRE(named.has_value());
    CHECK(named.value().name == std::vector<std::uint8_t>{'a', 'b'});
    const std::vector<std::uint8_t> long_name(0x21, 'x');
    auto too_long = descriptor({0xFFFFFFFE, 5});
    too_long.insert(too_long.end(), long_name.begin(), long_name.end());
    CHECK(wh::match_setup::map_request(too_long).error().blocker == SetupBlocker::NAMED_MAP);
    CHECK(wh::match_setup::land_source(too_long).error().blocker == SetupBlocker::NAMED_MAP);
    // A named map's source is its name up to the terminator; the setup reads
    // the picture.
    const auto named_land = wh::match_setup::land_source(descriptor({0xFFFFFFFE, 5}, {'a', 'b', 0, 'c'}));
    REQUIRE(named_land.has_value());
    CHECK(std::get<wh::assets::NamedMap>(named_land.value()) ==
          wh::assets::NamedMap{.name = "ab", .picture = {}, .rolling_seed = 0});

    for (const std::uint32_t kind : {0xFFFFFFFDu, 0xFFFFFFFCu}) {
        const auto numbered = wh::match_setup::map_request(descriptor({kind, 5, 12}));
        REQUIRE(numbered.has_value());
        CHECK(numbered.value().number == 12);
        CHECK(wh::match_setup::map_request(descriptor({kind, 5})).error().blocker == SetupBlocker::NAMED_MAP);
        CHECK(wh::match_setup::land_source(descriptor({kind, 5, 12})).error().blocker == SetupBlocker::NAMED_MAP);
    }

    CHECK(wh::match_setup::map_request(descriptor({0, 9})).value().seed == 9);
    const auto other = wh::match_setup::map_request(descriptor({0xFFFFFFFB, 9, 12}));
    REQUIRE(other.has_value());
    CHECK(other.value().name.empty());
    CHECK(other.value().number == 0);
    CHECK(wh::match_setup::land_source(descriptor({0, 9})).error().blocker == SetupBlocker::UNPORTED);
    CHECK(wh::match_setup::land_source(descriptor({0xFFFFFFFB, 9})).error().blocker == SetupBlocker::UNPORTED);
}

TEST_CASE("a descriptor too short for its fields stops", "[replay map]") {
    CHECK(wh::match_setup::map_request(descriptor({}, {1, 2})).error().blocker == SetupBlocker::UNPORTED);
    CHECK(wh::match_setup::land_source(descriptor({}, {1, 2})).error().blocker == SetupBlocker::UNPORTED);
    CHECK(wh::match_setup::map_request(descriptor({0xFFFFFFFF})).error().blocker == SetupBlocker::UNPORTED);
    // A theme kind whose file does not read: WA.exe refuses the replay too.
    CHECK(wh::match_setup::land_source(descriptor({3, 0})).error().blocker == SetupBlocker::REFUSED_BY_WA);
}

TEST_CASE("a named map's name with no terminator is the whole name", "[replay map]") {
    const auto named = wh::match_setup::land_source(descriptor({0xFFFFFFFE, 5}, {'a', 'b'}));
    REQUIRE(named.has_value());
    CHECK(std::get<wh::assets::NamedMap>(named.value()).name == "ab");
}
