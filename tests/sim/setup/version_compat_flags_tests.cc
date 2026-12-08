// SPDX-License-Identifier: GPL-3.0-or-later
// The version flags case by case. The recordings (logic 400 and 500) reach only its first
// test; every branch was swept against WA.exe inside WA.exe.
#include <wh/sim/setup/participant_rules.hh>
#include <wh/sim/setup/version_compat_flags.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory>

using namespace wh::sim;
using namespace wh::sim::setup;

namespace {

// A participant record by index, written through the block's bytes so that
// an index past the 13 records lands where WA.exe reads it.
void set_record(SettingsBlock& settings, std::size_t index, std::int32_t engine_version, std::int32_t build) {
    auto bytes = bytes_of(settings);
    const std::size_t record = 4 + 0x50 * index;
    std::memcpy(bytes.data() + record + 0x44, &engine_version, sizeof(engine_version));
    std::memcpy(bytes.data() + record + 0x48, &build, sizeof(build));
    settings = settings_block_of(bytes);
}

// A block on the heap (it is 0xDC00 bytes) at the given logic version.
std::unique_ptr<SettingsBlock> block_at(std::int32_t logic_version) {
    auto settings = std::make_unique<SettingsBlock>();
    settings->logic_version = logic_version;
    return settings;
}

bool peers_flag(const SettingsBlock& settings) { return version_compat_flags(settings).peers_below_build_560; }

bool local_flag(const SettingsBlock& settings) { return version_compat_flags(settings).local_build_560_to_1130; }

bool select_flag(const SettingsBlock& settings) { return version_compat_flags(settings).select_worm_super; }

}  // namespace

TEST_CASE("from logic 343 on, and from -2 on, no flag is set", "[setup]") {
    const auto settings = block_at(343);
    settings->participant_count = 1;
    set_record(*settings, 0, 33, 100);
    settings->plays_recording = 1;
    CHECK(version_compat_flags(*settings) == VersionCompatFlags{});
    settings->logic_version = -2;
    CHECK(version_compat_flags(*settings) == VersionCompatFlags{.peers_below_build_560 = true});
}

TEST_CASE("offline, only a recording's header sets the build-560 flag", "[setup]") {
    const auto settings = block_at(100);
    settings->build = 100;
    CHECK_FALSE(peers_flag(*settings));  // not played back
    settings->plays_recording = 1;
    CHECK(peers_flag(*settings));  // an old build
    settings->build = 559;
    CHECK(peers_flag(*settings));
    settings->build = 560;
    CHECK_FALSE(peers_flag(*settings));
    settings->build = -1;  // compared unsigned: no build is a large one
    settings->header_format = 10;
    CHECK(peers_flag(*settings));
    settings->logic_version = 32;
    CHECK_FALSE(peers_flag(*settings));

    for (const std::uint32_t format : {11u, 15u}) {
        settings->header_format = format;
        CHECK(peers_flag(*settings));
    }

    for (const std::uint32_t format : {9u, 16u}) {
        settings->header_format = format;
        CHECK_FALSE(peers_flag(*settings));
    }
}

TEST_CASE("online, the first record decides below build 560, else the records below it vote", "[setup]") {
    const auto settings = block_at(300);
    settings->participant_count = 1;
    set_record(*settings, 0, 0, 559);
    CHECK(peers_flag(*settings));
    set_record(*settings, 0, 33, -1);
    CHECK(peers_flag(*settings));
    set_record(*settings, 0, 32, -1);
    CHECK_FALSE(peers_flag(*settings));

    settings->participant_count = 3;
    set_record(*settings, 0, 0, 560);  // abstains
    set_record(*settings, 1, 0, 100);  // keeps the old rules
    set_record(*settings, 2, 0, -1);   // does not
    CHECK_FALSE(peers_flag(*settings));  // a tie
    settings->participant_count = 4;
    set_record(*settings, 3, 40, -1);
    CHECK(peers_flag(*settings));
    CHECK_FALSE(local_flag(*settings));  // only in playback
}

TEST_CASE("in playback the local participant's own record overrides the vote", "[setup]") {
    const auto settings = block_at(300);
    settings->plays_recording = 1;
    settings->participant_count = 2;
    set_record(*settings, 0, 0, 600);
    set_record(*settings, 1, 0, 100);  // the vote: 1 to 0
    settings->local_participant = -1;
    CHECK_FALSE(peers_flag(*settings));
    settings->local_participant = 0;  // build 600: the vote stands
    CHECK(peers_flag(*settings));
    CHECK(local_flag(*settings));  // 560..1130
    set_record(*settings, 0, 0, 1130);
    CHECK(local_flag(*settings));
    set_record(*settings, 0, 0, 1131);
    CHECK_FALSE(local_flag(*settings));
    set_record(*settings, 0, 0, 2000);
    set_record(*settings, 1, 0, -1);  // the vote: 0 to 1
    CHECK_FALSE(peers_flag(*settings));

    settings->local_participant = 1;
    set_record(*settings, 1, 0, 5);
    CHECK(peers_flag(*settings));
    CHECK_FALSE(local_flag(*settings));  // build 5
    set_record(*settings, 1, 33, -1);
    CHECK(peers_flag(*settings));
}

TEST_CASE("a local record naming no build falls back to the header and the peers", "[setup]") {
    const auto settings = block_at(300);
    settings->plays_recording = 1;
    settings->participant_count = 1;
    set_record(*settings, 0, 0, -1);
    settings->header_format = 10;
    CHECK(peers_flag(*settings));
    settings->logic_version = 32;
    CHECK_FALSE(peers_flag(*settings));
    settings->header_format = 12;
    CHECK(peers_flag(*settings));
    settings->peers = 1;
    CHECK_FALSE(peers_flag(*settings));
    settings->peers = 0;

    for (const std::uint32_t format : {9u, 16u}) {
        settings->header_format = format;
        CHECK_FALSE(peers_flag(*settings));
    }
}

TEST_CASE("the build-560-to-1130 flag needs a local participant even offline", "[setup]") {
    const auto settings = block_at(300);
    settings->plays_recording = 1;
    settings->build = 100;
    set_record(*settings, 0, 0, 700);
    settings->local_participant = -1;
    CHECK(peers_flag(*settings));
    CHECK_FALSE(local_flag(*settings));
    settings->local_participant = 0;
    CHECK(local_flag(*settings));
}

TEST_CASE("below logic -2 the Select Worm flag follows build 1003 the other way round", "[setup]") {
    const auto settings = block_at(-3);
    CHECK(select_flag(*settings));  // offline, not played back
    settings->plays_recording = 1;
    settings->build = 1002;
    CHECK_FALSE(select_flag(*settings));
    settings->build = 1003;
    CHECK(select_flag(*settings));

    settings->plays_recording = 0;
    settings->participant_count = 1;
    set_record(*settings, 0, 0, 1002);
    CHECK_FALSE(select_flag(*settings));
    set_record(*settings, 0, -3, -1);
    CHECK(select_flag(*settings));
    set_record(*settings, 0, -2, -1);
    CHECK_FALSE(select_flag(*settings));

    set_record(*settings, 0, 0, 1003);  // abstains: a 0 to 0 vote keeps the flag
    CHECK(select_flag(*settings));
    settings->participant_count = 2;
    set_record(*settings, 1, 0, 5);
    CHECK_FALSE(select_flag(*settings));
}

TEST_CASE("in playback the local record overrides the Select Worm vote below build 1003", "[setup]") {
    const auto settings = block_at(-3);
    settings->plays_recording = 1;
    settings->participant_count = 2;
    set_record(*settings, 0, 0, 1003);
    set_record(*settings, 1, 0, 1500);  // the vote: 0 to 0
    settings->local_participant = -1;
    CHECK(select_flag(*settings));
    settings->local_participant = 1;  // build 1500: the vote stands
    CHECK(select_flag(*settings));
    set_record(*settings, 1, -3, -1);
    CHECK(select_flag(*settings));
    set_record(*settings, 1, 0, 4);
    CHECK_FALSE(select_flag(*settings));
}

TEST_CASE("records past the thirteenth are read from what follows them", "[setup]") {
    const auto settings = block_at(300);
    settings->plays_recording = 1;
    settings->participant_count = 14;

    for (std::size_t index = 0; index < 14; ++index) {
        set_record(*settings, index, 0, 600);
    }

    settings->local_participant = 13;
    set_record(*settings, 13, 0, 7);
    CHECK(peers_flag(*settings));
}

TEST_CASE("the simulation keeps the Select Worm flag", "[setup]") {
    const auto settings = block_at(-3);
    MatchSetup setup;
    apply_version_compat_flags(*settings, setup);
    CHECK(setup.select_worm_super == 1);
    settings->logic_version = 0;
    apply_version_compat_flags(*settings, setup);
    CHECK(setup.select_worm_super == 0);
}
