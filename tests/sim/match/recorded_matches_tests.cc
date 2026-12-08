// SPDX-License-Identifier: GPL-3.0-or-later
// The checksum check: every match WA.exe
// played for the parity cases, recorded inside WA.exe, plays through
// wh-sim from its first step on its own, and after every step
// wh-sim's state has the digests WA.exe's had: both records of the sync
// stream, the landscape, and the state outside the stream. Where WA.exe
// changed its state between two steps (outside the engine step: its input,
// its instant replay's reload), the recording carries the state it changed
// to, and wh-sim takes the match over from there. The matches WA.exe played
// from a recording (dataset/played, recorded during WA.exe's playback of a
// .WAgame) play through wh-sim the same way.
#include <wh/sim/recording/recording.hh>

#include <support/dataset_files.hh>
#include <support/datasets.hh>
#include <support/delivery_trace.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::DeliveryTrace;
using wh::sim::testing::file_bytes;
using wh::sim::testing::recordings_in;

namespace {

// The first digest that differs after a step, or nothing.
std::optional<std::string> difference(const MatchState& state, const recording::Recording& match,
                                      const recording::Step& expected) {
    const StateImage image = write_state(state);
    if (recording::digest(image.hashed) != expected.hashed) {
        return "the hashed record";
    }

    if (recording::digest(image.unhashed) != expected.unhashed) {
        return "the unhashed record";
    }

    if (recording::landscape_digest(state.landscape) != expected.landscape) {
        return "the landscape";
    }

    if (recording::transient_digest(transient_of(state), match.digest_names) != expected.transient) {
        return "the state outside the stream";
    }

    return std::nullopt;
}

// Plays a recorded match through wh-sim, `observer` hearing every delivery:
// the first way it went apart from WA.exe, or nothing.
std::optional<std::string> play(const recording::Recording& match, MatchObserver* observer) {
    auto state = recording::starting_state(match);
    if (!state.has_value()) {
        return "no starting state";
    }

    for (std::size_t index = 0; index < match.steps.size(); ++index) {
        const recording::Step& expected = match.steps[index];
        if (expected.before) {
            state = recording::state_of(match, *expected.before);

            if (!state.has_value()) {
                return std::format("step {}: no state to take over", index + 1);
            }
        }

        before_recorded_step(*state);
        step(*state, expected.commands, expected.input, observer);

        if (const auto differs = difference(*state, match, expected)) {
            return std::format("step {} of {}: {} differs from WA.exe's", index + 1, match.steps.size(), *differs);
        }
    }

    if (!state->unported.parts.empty()) {
        return "a part that is not ported yet ran";
    }

    return std::nullopt;
}

// Every delivery each recorded match makes, as a DeliveryTrace folds them:
// a change that should move no message must leave these alone.
struct TraceGolden {
    std::string_view match;
    std::uint64_t deliveries;
    std::uint64_t hash;
};

constexpr std::array TRACE_GOLDENS{
    TraceGolden{"bazooka-hit", 151388, 0xECF0E3AA8CB00F2F},
    TraceGolden{"bazooka-panel", 148602, 0x819C42501CC68631},
    TraceGolden{"bazooka-turned", 145635, 0x0E2D48EE65248721},
    TraceGolden{"bazooka", 137554, 0xA485150C5BAB4769},
    TraceGolden{"chat-line", 101461, 0xE95CF41BF5538880},
    TraceGolden{"combined-keys", 252147, 0xDE49D354D36D0DA1},
    TraceGolden{"drown-moving", 279735, 0x82CAE03C70A42B5D},
    TraceGolden{"drowning", 278594, 0x9313ECA8C829110A},
    TraceGolden{"fall-and-grave", 471792, 0x0DC59CFBE710F673},
    TraceGolden{"first-second-picture", 6820, 0xEBD235052955CFF4},
    TraceGolden{"high-jump", 271095, 0x7FE1519D80867708},
    TraceGolden{"human-aim", 204548, 0x63165CBDE48D8C85},
    TraceGolden{"human-backflip", 184393, 0x0361F21582A757E9},
    TraceGolden{"human-jump", 191715, 0x5DDCF66C8AED7964},
    TraceGolden{"human-noop-keys", 184042, 0x3603027905F2C884},
    TraceGolden{"human-walk", 209587, 0x5366A8D6BBB9B688},
    TraceGolden{"instant-replay-no-damage", 457078, 0xCCB31E87AE2B31FE},
    TraceGolden{"instant-replay-skip", 511832, 0x02E928276A573A94},
    TraceGolden{"instant-replay", 512041, 0xACE09264B651599D},
    TraceGolden{"menu-draw", 71219, 0x1050993EB2D4AEB4},
    TraceGolden{"menu-quit", 71179, 0x612FB981EF835B90},
    TraceGolden{"menu-sudden-death", 423917, 0x44101B0D52D6A0D4},
    TraceGolden{"seed-0x9e3779b9", 135285, 0x2126F7C4092B2191},
    TraceGolden{"seed-3", 135285, 0x5BD731C26B6896D3},
    TraceGolden{"slope", 116591, 0xB0242B48B7F20844},
    TraceGolden{"sudden-death", 399473, 0xD16B4316D86FADAD},
    TraceGolden{"turn-change", 417654, 0x781D57B19A9C191E},
};

constexpr std::array PLAYED_GOLDENS{
    TraceGolden{"league-game-21295-1", 4151826, 0xF40C3650850473D3},
};

// The played matches' folder in the recordings dataset.
constexpr std::string_view PLAYED = "played";

// Plays the recorded match `name` (in the dataset's `folder`, its top when
// empty) with a DeliveryTrace attached: the digests show the state stayed
// WA.exe's, the trace that the same messages went to the same objects in the
// same order as before.
void check_recorded_match(std::string_view name, std::string_view folder = {},
                          std::span<const TraceGolden> goldens = TRACE_GOLDENS) {
    const auto match =
        recording::decode(file_bytes(wh::testing::recordings() / folder / std::format("{}.wasim", name)));
    REQUIRE(match.has_value());
    REQUIRE_FALSE(match.value().steps.empty());
    DeliveryTrace trace;
    if (const auto failure = play(match.value(), &trace)) {
        FAIL(*failure);
    }

    const auto golden = std::ranges::find(goldens, name, &TraceGolden::match);
    INFO("now: " << std::format("{{\"{}\", {}, 0x{:016X}}},", name, trace.deliveries(), trace.hash()));
    REQUIRE(golden != goldens.end());
    CHECK(golden->deliveries == trace.deliveries());
    CHECK(golden->hash == trace.hash());
}

}  // namespace

TEST_CASE("the dataset holds exactly the recorded matches with a trace golden", "[dataset]") {
    const std::vector<std::filesystem::path> files = recordings_in(wh::testing::recordings());
    REQUIRE(files.size() == TRACE_GOLDENS.size());

    for (const std::filesystem::path& path : files) {
        CHECK(std::ranges::contains(TRACE_GOLDENS, path.stem().string(), &TraceGolden::match));
    }
}

TEST_CASE("the played dataset holds exactly the played matches with a trace golden", "[dataset]") {
    const std::vector<std::filesystem::path> files = recordings_in(wh::testing::recordings() / PLAYED);
    REQUIRE(files.size() == PLAYED_GOLDENS.size());

    for (const std::filesystem::path& path : files) {
        CHECK(std::ranges::contains(PLAYED_GOLDENS, path.stem().string(), &TraceGolden::match));
    }
}

// A league match played online and ended by a surrender, as WA.exe plays its
// recording.
TEST_CASE("the played match league-game-21295-1 plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("league-game-21295-1", PLAYED, PLAYED_GOLDENS);
}

// One test case per match, so the test runner plays them side by side.
TEST_CASE("the recorded match bazooka plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("bazooka");
}

TEST_CASE("the recorded match bazooka-hit plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("bazooka-hit");
}

TEST_CASE("the recorded match menu-draw plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("menu-draw");
}

TEST_CASE("the recorded match menu-quit plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("menu-quit");
}

TEST_CASE("the recorded match menu-sudden-death plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("menu-sudden-death");
}

TEST_CASE("the recorded match chat-line plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("chat-line");
}

TEST_CASE("the recorded match combined-keys plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("combined-keys");
}

TEST_CASE("the recorded match drown-moving plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("drown-moving");
}

TEST_CASE("the recorded match drowning plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("drowning");
}

TEST_CASE("the recorded match fall-and-grave plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("fall-and-grave");
}

TEST_CASE("the recorded match first-second-picture plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("first-second-picture");
}

TEST_CASE("the recorded match high-jump plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("high-jump");
}

TEST_CASE("the recorded match human-aim plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("human-aim");
}

TEST_CASE("the recorded match human-backflip plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("human-backflip");
}

TEST_CASE("the recorded match human-jump plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("human-jump");
}

TEST_CASE("the recorded match human-noop-keys plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("human-noop-keys");
}

TEST_CASE("the recorded match human-walk plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("human-walk");
}

TEST_CASE("the recorded match instant-replay-no-damage plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("instant-replay-no-damage");
}

TEST_CASE("the recorded match instant-replay-skip plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("instant-replay-skip");
}

TEST_CASE("the recorded match instant-replay plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("instant-replay");
}

TEST_CASE("the recorded match seed-0x9e3779b9 plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("seed-0x9e3779b9");
}

TEST_CASE("the recorded match seed-3 plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("seed-3");
}

TEST_CASE("the recorded match slope plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("slope");
}

TEST_CASE("the recorded match sudden-death plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("sudden-death");
}

TEST_CASE("the recorded match turn-change plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("turn-change");
}

TEST_CASE("the recorded match bazooka-panel plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("bazooka-panel");
}

TEST_CASE("the recorded match bazooka-turned plays through wh-sim as it did in WA.exe", "[dataset]") {
    check_recorded_match("bazooka-turned");
}
