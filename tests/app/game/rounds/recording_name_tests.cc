// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/filesystem/game_folder.hh>
#include <wh/game/rounds/recording_name.hh>

#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using wh::filesystem::GameFolder;
using wh::game::name_first_round;
using wh::game::recording_name;
using wh::game::RecordingKind;
using wh::game::SavedRecording;
using wh::testing::TempFolder;

namespace {

// 3 July 2026, 02:04:05 UTC: each field shows its leading zero.
constexpr std::int64_t STARTED = 1'783'044'245;

std::vector<std::uint8_t> bytes(std::string_view text) {
    std::vector<std::uint8_t> converted;
    std::ranges::transform(text, std::back_inserter(converted),
                           [](char unit) { return static_cast<std::uint8_t>(unit); });
    return converted;
}

}  // namespace

TEST_CASE("a recording is named for when its round started, its kind and its teams, as WA names it", "[game]") {
    const std::vector<std::vector<std::uint8_t>> teams{bytes("2-UP"), bytes("3-UP")};
    CHECK(recording_name(STARTED, RecordingKind::OFFLINE, teams) == "2026-07-03 02.04.05 [Offline] 2-UP, 3-UP.WAgame");
    CHECK(recording_name(STARTED, RecordingKind::ONLINE, teams) == "2026-07-03 02.04.05 [Online] 2-UP, 3-UP.WAgame");
    CHECK(recording_name(STARTED, RecordingKind::OFFLINE, {}) == "2026-07-03 02.04.05 [Offline] .WAgame");
}

TEST_CASE("a recording's name has '_' for what no file name takes, and for the signs WA's code page row drops",
          "[game]") {
    // " > < | * ? : \ / and the control bytes.
    const std::vector<std::vector<std::uint8_t>> unnamed{bytes("a\"b>c<d|e*f?g:h\\i/j\tk")};
    CHECK(recording_name(STARTED, RecordingKind::OFFLINE, unnamed) ==
          "2026-07-03 02.04.05 [Offline] a_b_c_d_e_f_g_h_i_j_k.WAgame");

    // 127 is kept. Of Windows-1252's upper half the row keeps 159 to 161,
    // 163 and the letters from 191: the euro, the cent and the signs between
    // are '_'.
    const std::vector<std::vector<std::uint8_t>> signs{
        {0x7F, 0x80, 0x9E, 0x9F, 0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xBE, 0xBF, 0xE9}};
    CHECK(recording_name(STARTED, RecordingKind::OFFLINE, signs) ==
          "2026-07-03 02.04.05 [Offline] \x7F__Ÿ ¡_£__¿é.WAgame");
}

TEST_CASE("a recording's name gives its start's date and time in UTC, as gmtime does", "[game]") {
    // Each day from 1900 to 2200, at a time that moves through the day, and
    // the ends of days around the leap days and the century years.
    constexpr std::int64_t SECONDS_A_DAY = 86'400;
    constexpr std::int64_t STEP_SECONDS = 37;
    const std::int64_t first = std::chrono::sys_days(std::chrono::year(1900) / 1 / 1).time_since_epoch().count();
    const std::int64_t last = std::chrono::sys_days(std::chrono::year(2200) / 12 / 31).time_since_epoch().count();
    std::int64_t in_day = 0;
    for (std::int64_t day = first; day <= last; ++day) {
        for (const std::int64_t at : {in_day, SECONDS_A_DAY - 1}) {
            const std::chrono::sys_seconds moment{std::chrono::seconds(day * SECONDS_A_DAY + at)};
            const std::string expected = std::format("{:%Y-%m-%d %H.%M.%S} [Offline] .WAgame", moment);
            const std::string named = recording_name(moment.time_since_epoch().count(), RecordingKind::OFFLINE, {});
            if (named != expected) {
                CAPTURE(day, at);
                REQUIRE(named == expected);
            }
        }

        in_day = (in_day + STEP_SECONDS) % SECONDS_A_DAY;
    }
}

TEST_CASE("a round of a match of several has its round after its kind, its sign kept", "[game]") {
    const std::vector<std::vector<std::uint8_t>> players{bytes("@Host"), bytes("Guest")};
    CHECK(recording_name(STARTED, RecordingKind::ONLINE, players, 1) ==
          "2026-07-03 02.04.05 [Online Round 1] @Host, Guest.WAgame");
    CHECK(recording_name(STARTED, RecordingKind::ONLINE, players, 2) ==
          "2026-07-03 02.04.05 [Online Round 2] @Host, Guest.WAgame");
    CHECK(recording_name(STARTED, RecordingKind::ONLINE, players, 0) ==
          "2026-07-03 02.04.05 [Online] @Host, Guest.WAgame");
}

TEST_CASE("a match's first recording is renamed as its first round once a second starts", "[game]") {
    const TempFolder temp("recording_name");
    const GameFolder folder(temp.root());
    const std::vector<std::vector<std::uint8_t>> players{bytes("@Host"), bytes("Guest")};
    const SavedRecording first{.name = recording_name(STARTED, RecordingKind::ONLINE, players),
                               .first_round_name = recording_name(STARTED, RecordingKind::ONLINE, players, 1)};
    const std::vector<std::uint8_t> recorded{1, 2, 3};
    REQUIRE(folder.save(std::format("User\\Games\\{}", first.name), recorded));

    REQUIRE(name_first_round(temp.root(), first));
    CHECK(folder.read(std::format("User\\Games\\{}", first.first_round_name.value_or(""))) == recorded);
    CHECK_FALSE(folder.read(std::format("User\\Games\\{}", first.name)));

    // Gone, it isn't renamed, and the player is told which.
    const auto again = name_first_round(temp.root(), first);
    REQUIRE_FALSE(again);
    CHECK(again.error().contains(first.name));
}

TEST_CASE("a later round's recording isn't renamed as a first round", "[game]") {
    const TempFolder temp("recording_name_later");
    const std::vector<std::vector<std::uint8_t>> players{bytes("@Host"), bytes("Guest")};
    const SavedRecording later{.name = recording_name(STARTED, RecordingKind::ONLINE, players, 2),
                               .first_round_name = std::nullopt};
    const auto named = name_first_round(temp.root(), later);
    REQUIRE_FALSE(named);
    CHECK(named.error().contains("isn't a match's first round"));
}
