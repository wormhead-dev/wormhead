// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::LoadProgress: the total WA.exe counts toward, the steps
// that publish, and a loading that makes more steps than its total.
#include <wh/match_engine/load_progress.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

using wh::match_engine::LoadProgress;
using wh::match_engine::LoadPublished;

namespace {

// Every step's publishing over `steps` steps.
std::vector<LoadPublished> published(LoadProgress& progress, std::int32_t steps) {
    std::vector<LoadPublished> all;

    for (std::int32_t step = 0; step < steps; ++step) {
        if (const std::optional<LoadPublished> told = progress.advance()) {
            all.push_back(*told);
        }
    }

    return all;
}

}  // namespace

TEST_CASE("the total counts the sprites, and with sound the effects and each team's speech", "[load_progress]") {
    CHECK(LoadProgress::total_steps(false, 4) == 685);
    CHECK(LoadProgress::total_steps(true, 0) == 811);
    CHECK(LoadProgress::total_steps(true, 2) == 923);
    CHECK(LoadProgress(923).total() == 923);
}

TEST_CASE("the first step publishes, then each that moves the percent 4 from the last", "[load_progress]") {
    LoadProgress progress(LoadProgress::total_steps(false, 0));
    // 100 * 1 / 685 is 0, which publishes against the -100 held before.
    CHECK(progress.advance() == LoadPublished{.percent = 0, .phase = 95});
    CHECK_FALSE(progress.advance().has_value());
    // Step 28 is the first at 4 percent.
    const std::vector<LoadPublished> next = published(progress, 26);
    REQUIRE(next.size() == 1);
    CHECK(next[0] == LoadPublished{.percent = 4, .phase = (28 << 16) / 685});
    CHECK(progress.steps() == 28);
}

TEST_CASE("a loading of more steps than its total ends past 100, handed on as 100", "[load_progress]") {
    // Without sound the loaders make 694 sprite steps against 685.
    LoadProgress progress(LoadProgress::total_steps(false, 0));
    const std::vector<LoadPublished> all = published(progress, 694);
    // 0, 4, ..., 100: 26 publishings, the last at step 685.
    REQUIRE(all.size() == 26);
    CHECK(all.back() == LoadPublished{.percent = 100, .phase = 0x10000});
    // Step 694 is 101 percent, within 4 of the 100 held: no more.
    CHECK(progress.steps() == 694);

    // Undercounted far enough, the percent held runs past 100 and goes on
    // publishing, held to 100, while the phase goes past 1.
    LoadProgress short_total(10);
    const std::vector<LoadPublished> past = published(short_total, 12);
    REQUIRE(past.size() == 12);
    CHECK(past[10] == LoadPublished{.percent = 100, .phase = (11 << 16) / 10});
}

TEST_CASE("past 100 the percent kept is not held to 100: it publishes each 4 past the last", "[load_progress]") {
    // 110 steps of a total of 100: 1, 5, ..., 97, then 101, 105 and 109,
    // each handed on as 100. Were the percent kept held to 100, every step
    // from 104 on would publish.
    constexpr std::int32_t TOTAL = 100;
    constexpr std::int32_t STEPS = 110;
    LoadProgress progress(TOTAL);
    std::vector<std::int32_t> steps_published;
    for (std::int32_t step = 1; step <= STEPS; ++step) {
        if (const std::optional<LoadPublished> told = progress.advance()) {
            steps_published.push_back(step);
            CHECK(told->percent == std::min(step, TOTAL));
        }
    }

    REQUIRE(steps_published.size() == 28);
    CHECK(steps_published[24] == 97);
    CHECK(std::vector(steps_published.end() - 3, steps_published.end()) == std::vector<std::int32_t>{101, 105, 109});
}
