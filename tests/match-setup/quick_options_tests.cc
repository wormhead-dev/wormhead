// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/game_files/scheme.hh>
#include <wh/match_setup/quick_options.hh>

#include <support/builtin_schemes_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <tuple>

using wh::assets::SchemeOption;
using wh::match_setup::QUICK_OPTIONS;
using wh::match_setup::QuickOption;
using wh::match_setup::scheme_option;
using wh::match_setup::shown_quick_option;
using wh::match_setup::step_quick_option;
using wh::match_setup::StepEnds;
using wh::match_setup::StepWay;

namespace {

// A signed scheme byte, as the times store it.
constexpr std::uint8_t signed_byte(std::int32_t value) { return static_cast<std::uint8_t>(value); }

std::uint8_t up(QuickOption option, std::uint8_t byte, StepEnds ends = StepEnds::WRAP) {
    return step_quick_option(option, byte, StepWay::UP, ends);
}

std::uint8_t down(QuickOption option, std::uint8_t byte, StepEnds ends = StepEnds::WRAP) {
    return step_quick_option(option, byte, StepWay::DOWN, ends);
}

}  // namespace

TEST_CASE("the quick options set the scheme's turn time, round time, wins, worm select, energy and placing",
          "[quick-options]") {
    const auto [option, byte] = GENERATE(std::tuple(QuickOption::TURN_TIME, SchemeOption::TURN_TIME),
                                         std::tuple(QuickOption::ROUND_TIME, SchemeOption::ROUND_TIME),
                                         std::tuple(QuickOption::WINS, SchemeOption::NUMBER_OF_WINS),
                                         std::tuple(QuickOption::WORM_SELECT, SchemeOption::WORM_SELECT),
                                         std::tuple(QuickOption::WORM_ENERGY, SchemeOption::INITIAL_WORM_ENERGY),
                                         std::tuple(QuickOption::PLACING_WORMS, SchemeOption::MANUAL_WORM_PLACEMENT));
    CHECK(scheme_option(option) == byte);
}

TEST_CASE("the Match setup page lists each quick option once: turn, round, wins, worm select, energy, placing",
          "[quick-options]") {
    CHECK(QUICK_OPTIONS == std::array{QuickOption::TURN_TIME, QuickOption::ROUND_TIME, QuickOption::WINS,
                                      QuickOption::WORM_SELECT, QuickOption::WORM_ENERGY, QuickOption::PLACING_WORMS});
    const QuickOption option = GENERATE(QuickOption::TURN_TIME, QuickOption::ROUND_TIME, QuickOption::WINS,
                                        QuickOption::WORM_SELECT, QuickOption::WORM_ENERGY, QuickOption::PLACING_WORMS);
    CHECK(std::ranges::count(QUICK_OPTIONS, option) == 1);
}

TEST_CASE("turn time steps through its presets from infinite to two minutes, and round", "[quick-options]") {
    std::uint8_t byte = signed_byte(-1);
    for (const std::int32_t preset : {15, 20, 30, 45, 60, 90, 120, -1}) {
        byte = up(QuickOption::TURN_TIME, byte);
        CHECK(shown_quick_option(QuickOption::TURN_TIME, byte) == preset);
    }

    CHECK(down(QuickOption::TURN_TIME, signed_byte(-1)) == 120);
    CHECK(down(QuickOption::TURN_TIME, 15) == signed_byte(-1));
}

TEST_CASE("a value between two presets goes up to the upper one, and down to the lower one", "[quick-options]") {
    CHECK(up(QuickOption::TURN_TIME, 25) == 30);
    CHECK(down(QuickOption::TURN_TIME, 25) == 20);
    CHECK(up(QuickOption::WORM_ENERGY, 1) == 15);
    CHECK(down(QuickOption::WORM_ENERGY, 120) == 100);
    CHECK(up(QuickOption::ROUND_TIME, signed_byte(-100)) == signed_byte(-90));
}

TEST_CASE("past the last preset a click goes round to the first, and before the first to the last", "[quick-options]") {
    CHECK(up(QuickOption::WORM_ENERGY, 250) == 15);
    CHECK(up(QuickOption::WORM_ENERGY, 255) == 15);
    CHECK(down(QuickOption::WORM_ENERGY, 15) == 250);
    CHECK(down(QuickOption::WORM_ENERGY, 10) == 250);
    CHECK(up(QuickOption::ROUND_TIME, 127) == signed_byte(-120));
    CHECK(down(QuickOption::ROUND_TIME, signed_byte(-128)) == 120);
}

TEST_CASE("a wheel notch stops at the ends, where a value past them stays", "[quick-options]") {
    CHECK(up(QuickOption::WORM_ENERGY, 250, StepEnds::STOP) == 250);
    CHECK(up(QuickOption::WORM_ENERGY, 255, StepEnds::STOP) == 255);
    CHECK(down(QuickOption::WORM_ENERGY, 15, StepEnds::STOP) == 15);
    CHECK(up(QuickOption::WORM_ENERGY, 100, StepEnds::STOP) == 150);
    CHECK(down(QuickOption::TURN_TIME, signed_byte(-1), StepEnds::STOP) == signed_byte(-1));
    CHECK(up(QuickOption::WINS, 9, StepEnds::STOP) == 9);
    CHECK(down(QuickOption::WINS, 0, StepEnds::STOP) == 0);
    CHECK(up(QuickOption::WINS, 2, StepEnds::STOP) == 3);
}

TEST_CASE("round time below 0 is seconds and above minutes, and steps through both", "[quick-options]") {
    std::uint8_t byte = signed_byte(-120);
    for (const std::int32_t preset : {-90, -60, -30, 0, 5, 10, 15, 20, 25, 30, 60, 120, -120}) {
        byte = up(QuickOption::ROUND_TIME, byte);
        CHECK(shown_quick_option(QuickOption::ROUND_TIME, byte) == preset);
    }
}

TEST_CASE("wins step through 0, 1, 2, 3, 5, 7 and 9, and a byte between them shows the picture below",
          "[quick-options]") {
    std::uint8_t byte = 0;
    for (const std::uint8_t wins : std::array<std::uint8_t, 7>{1, 2, 3, 5, 7, 9, 0}) {
        byte = up(QuickOption::WINS, byte);
        CHECK(byte == wins);
    }

    CHECK(down(QuickOption::WINS, 0) == 9);
    CHECK(shown_quick_option(QuickOption::WINS, 9) == 6);
    CHECK(shown_quick_option(QuickOption::WINS, 4) == 3);
    CHECK(shown_quick_option(QuickOption::WINS, 200) == 6);
    CHECK(up(QuickOption::WINS, 4) == 5);
    CHECK(down(QuickOption::WINS, 4) == 2);
}

TEST_CASE("worm select goes Off, On, Random and round, and placing worms Off and On", "[quick-options]") {
    CHECK(up(QuickOption::WORM_SELECT, 0) == 1);
    CHECK(up(QuickOption::WORM_SELECT, 1) == 2);
    CHECK(up(QuickOption::WORM_SELECT, 2) == 0);
    CHECK(down(QuickOption::WORM_SELECT, 0) == 2);
    CHECK(shown_quick_option(QuickOption::WORM_SELECT, 2) == 2);
    CHECK(up(QuickOption::PLACING_WORMS, 0) == 1);
    CHECK(up(QuickOption::PLACING_WORMS, 1) == 0);
    CHECK(down(QuickOption::PLACING_WORMS, 1) == 0);
    CHECK(shown_quick_option(QuickOption::PLACING_WORMS, 1) == 1);
}

TEST_CASE("a number control shows its byte, signed for the times", "[quick-options]") {
    CHECK(shown_quick_option(QuickOption::WORM_ENERGY, 200) == 200);
    CHECK(shown_quick_option(QuickOption::TURN_TIME, signed_byte(-1)) == -1);
    CHECK(shown_quick_option(QuickOption::ROUND_TIME, signed_byte(-30)) == -30);
}

TEST_CASE("an off-list worm select or placing byte shows as the last picture, and a stop writes its value",
          "[quick-options]") {
    CHECK(shown_quick_option(QuickOption::WORM_SELECT, 5) == 2);
    CHECK(shown_quick_option(QuickOption::PLACING_WORMS, 7) == 1);
    CHECK(up(QuickOption::WORM_SELECT, 5) == 0);
    CHECK(down(QuickOption::WORM_SELECT, 5) == 1);
    CHECK(up(QuickOption::WORM_SELECT, 5, StepEnds::STOP) == 2);
    CHECK(up(QuickOption::WINS, 200, StepEnds::STOP) == 9);
}

TEST_CASE("a built-in's quick options show the values its bytes hold", "[quick-options]") {
    namespace made = wh::assets::test;
    const wh::assets::SchemeBody builtin = made::made_builtin_schemes().load(1);
    const auto shown = [&builtin](QuickOption option) {
        return shown_quick_option(option, builtin.option(scheme_option(option)));
    };
    CHECK(shown(QuickOption::TURN_TIME) == made::MADE_TURN_TIME);
    CHECK(shown(QuickOption::ROUND_TIME) == made::MADE_ROUND_TIME);
    CHECK(shown(QuickOption::WORM_ENERGY) == made::MADE_WORM_ENERGY);
    CHECK(shown(QuickOption::WINS) == made::MADE_WINS);
    CHECK(shown(QuickOption::WORM_SELECT) == 1);
    CHECK(shown(QuickOption::PLACING_WORMS) == 0);
}

TEST_CASE("for every byte, a click lands on the option's list, a stop never leaves it, and up then down comes back",
          "[quick-options]") {
    const QuickOption option = GENERATE(from_range(QUICK_OPTIONS));
    CAPTURE(option);
    // The bytes a click from 0 goes round through: the option's list.
    std::set<std::uint8_t> listed;
    for (std::uint8_t byte = up(option, 0); listed.insert(byte).second; byte = up(option, byte)) {
    }

    for (int value = 0; value <= UINT8_MAX; ++value) {
        const auto byte = static_cast<std::uint8_t>(value);
        CAPTURE(value);
        for (const StepWay way : {StepWay::UP, StepWay::DOWN}) {
            CHECK(listed.contains(step_quick_option(option, byte, way, StepEnds::WRAP)));
            const std::uint8_t stopped = step_quick_option(option, byte, way, StepEnds::STOP);
            CHECK((listed.contains(stopped) || stopped == byte));
        }

        if (listed.contains(byte)) {
            CHECK(down(option, up(option, byte)) == byte);
            CHECK(up(option, down(option, byte)) == byte);
        }
    }
}

TEST_CASE("each built-in scheme's quick options step and come back", "[quick-options]") {
    const QuickOption option = GENERATE(from_range(QUICK_OPTIONS));
    const std::int32_t index = GENERATE(range(1, 18));
    CAPTURE(option, index);
    const std::uint8_t byte = wh::assets::test::made_builtin_schemes().load(index).option(scheme_option(option));
    const std::uint8_t stepped = up(option, byte);
    CHECK(down(option, stepped) == byte);
}
