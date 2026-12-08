// SPDX-License-Identifier: GPL-3.0-or-later
// Writes the state stream fuzz target's seeds (fuzz/state_stream_fuzz.cc)
// from the recorded matches: wh-sim plays a recording to a chosen step and
// its state there, in the target's input format, is one seed. Hidden; run it
// by its tag when the dataset or the stream's layout changes.
#include <wh/sim/recording/recording.hh>

#include <support/datasets.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace wh::sim;

namespace {

// The fuzz target's logic versions, in its order.
constexpr std::array<std::int32_t, 8> VERSIONS{391, 392, 400, 496, 497, 503, 0x7FFF, -1};

struct Seed {
    std::string match;
    double at;  // how far into the match, 0 to 1
};

std::vector<std::uint8_t> file_bytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> bytes;
    std::transform(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>(), std::back_inserter(bytes),
                   [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

}  // namespace

TEST_CASE("write the state stream fuzz seeds", "[.seeds]") {
    const std::filesystem::path out = std::filesystem::path(WH_SIM_FUZZ_DIR) / "dataset" / "state_stream_fuzz";
    std::filesystem::create_directories(out);

    for (const Seed& seed : {Seed{"first-second-picture", 0.0}, Seed{"fall-and-grave", 1.0}, Seed{"sudden-death", 1.0},
                             Seed{"instant-replay", 0.5}, Seed{"drowning", 1.0}, Seed{"turn-change", 0.5}}) {
        const auto match = recording::decode(file_bytes(wh::testing::recordings() / (seed.match + ".wasim")));
        REQUIRE(match.has_value());
        auto state = recording::starting_state(match.value());
        REQUIRE(state.has_value());
        const auto steps = static_cast<std::size_t>(seed.at * static_cast<double>(match.value().steps.size()));
        for (std::size_t index = 0; index < steps; ++index) {
            const recording::Step& next = match.value().steps[index];
            if (next.before) {
                state = recording::state_of(match.value(), *next.before);
            }

            step(state.value(), next.commands, next.input);
        }

        const auto version = std::ranges::find(VERSIONS, state.value().settings.logic_version);
        REQUIRE(version != VERSIONS.end());
        const StateImage image = write_state(state.value());
        std::vector<std::uint8_t> bytes;
        bytes.push_back(static_cast<std::uint8_t>((version - VERSIONS.begin()) |
                                                  (state.value().settings.weapon_drop_flags_hidden ? 0x08 : 0) |
                                                  (state.value().settings.tracked_objects ? 0x10 : 0)));

        for (int shift = 0; shift < 24; shift += 8) {
            bytes.push_back(static_cast<std::uint8_t>(image.hashed.size() >> shift));
        }

        bytes.insert(bytes.end(), image.hashed.begin(), image.hashed.end());
        bytes.insert(bytes.end(), image.unhashed.begin(), image.unhashed.end());
        std::ofstream file(out / seed.match, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
}
