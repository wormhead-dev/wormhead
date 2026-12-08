// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/replays/replay_facts.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>

#include <support/dataset_files.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace wagame = wh::protocol::wagame;

using wh::game::read_logic_version;
using wh::game::read_replay_facts;
using wh::game::ReplayFacts;
using wh::game::ReplayTeam;
using wh::game::too_old;
using wh::testing::TempFolder;

// An offline match 3.8.1 recorded: 3-UP and 2-UP, three worms each, 323
// frames of 20 ms.
const std::filesystem::path SHORT_RECORDING = WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame";
constexpr std::uint64_t SHORT_LENGTH_MS = 6460U;
// A recording of logic version 0.
const std::filesystem::path OLD_RECORDING = WH_PROTOCOL_DATASET_DIR "/offline-logic0.WAgame";

std::filesystem::path write(const TempFolder& temp, std::string_view name, const std::vector<std::uint8_t>& bytes) {
    std::string text(bytes.size(), '\0');
    std::ranges::transform(bytes, text.begin(), [](std::uint8_t byte) { return static_cast<char>(byte); });
    const std::filesystem::path file = temp.root() / name;
    std::ofstream(file, std::ios::binary) << text;
    return file;
}

// The short recording with its header changed.
std::filesystem::path changed(const TempFolder& temp, void (*change)(wagame::Header&)) {
    auto file = wagame::parse(wh::sim::testing::file_bytes(SHORT_RECORDING)).value();
    auto header = wagame::parse_header(file.header, file.container_format).value();
    change(header);
    file.header = wagame::write_header(header).value();
    return write(temp, "changed.WAgame", wagame::write(file));
}

}  // namespace

TEST_CASE("a recording's facts are its logic version, its game, its teams and its length", "[game]") {
    CHECK(read_replay_facts(SHORT_RECORDING) ==
          ReplayFacts{.logic_version = 500,
                      .made_by_3_8_1 = true,
                      .teams = {ReplayTeam{.name = "3-UP", .alliance = 0, .worms = 3},
                                ReplayTeam{.name = "2-UP", .alliance = 1, .worms = 3}},
                      .length_ms = SHORT_LENGTH_MS});
    CHECK(read_logic_version(SHORT_RECORDING) == 500);
}

TEST_CASE("a recording below logic version 33 is too old", "[game]") {
    CHECK(too_old(0));
    CHECK(too_old(32));
    CHECK_FALSE(too_old(33));
    CHECK_FALSE(too_old(500));

    CHECK(read_logic_version(OLD_RECORDING) == 0);
    CHECK(read_replay_facts(OLD_RECORDING).value().logic_version == 0);
}

TEST_CASE("a recording whose frames between turns WA runs itself has no length, as it holds only the turns' frames",
          "[game]") {
    const TempFolder temp("wh-app-game-facts");
    const auto online = changed(temp, [](wagame::Header& header) { header.prefix.recorded_online = true; });

    const ReplayFacts facts = read_replay_facts(online).value();
    CHECK_FALSE(facts.length_ms);
    CHECK(facts.teams.size() == 2);
}

TEST_CASE("only 3.8.1's build stamp says 3.8.1 made the recording", "[game]") {
    const TempFolder temp("wh-app-game-facts");
    const auto other = changed(temp, [](wagame::Header& header) { header.build_stamp.value().key ^= 1U; });
    CHECK_FALSE(read_replay_facts(other).value().made_by_3_8_1);

    const auto unstamped = changed(temp, [](wagame::Header& header) {
        header.prefix.format_version = 15;
        header.build_stamp.reset();
    });
    CHECK_FALSE(read_replay_facts(unstamped).value().made_by_3_8_1);
}

TEST_CASE("a recording whose commands don't read has no length", "[game]") {
    const TempFolder temp("wh-app-game-facts");
    auto file = wagame::parse(wh::sim::testing::file_bytes(SHORT_RECORDING)).value();
    file.body.insert(file.body.end(), {0xFF, 0xFF, 0xFF});
    const auto broken = write(temp, "broken.WAgame", wagame::write(file));

    const ReplayFacts facts = read_replay_facts(broken).value();
    CHECK(facts.logic_version == 500);
    CHECK_FALSE(facts.length_ms);
}

TEST_CASE("a team's name is read as Windows-1252", "[game]") {
    const TempFolder temp("wh-app-game-facts");
    const auto named = changed(temp, [](wagame::Header& header) {
        header.teams[0].value().name = wagame::CountedString<16>{.bytes = {'B', 0xF3, 'b', 'r', 0x80}};
    });

    CHECK(read_replay_facts(named).value().teams.front().name ==
          "B\xC3\xB3"
          "br\xE2\x82\xAC");
}

TEST_CASE("a file that doesn't open or isn't a recording has no facts", "[game]") {
    const TempFolder temp("wh-app-game-facts");
    const auto missing = temp.root() / "missing.WAgame";
    CHECK_FALSE(read_replay_facts(missing));
    CHECK_FALSE(read_logic_version(missing));

    const auto text = write(temp, "text.WAgame", {'n', 'o', 't', ' ', 'W', 'A'});
    CHECK_FALSE(read_replay_facts(text));
    CHECK_FALSE(read_logic_version(text));

    // "WA", format 20, a 1-byte map descriptor and a header said to be far
    // longer than the file.
    const auto cut = write(temp, "cut.WAgame", {'W', 'A', 20, 0, 1, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F});
    CHECK_FALSE(read_replay_facts(cut));
    CHECK_FALSE(read_logic_version(cut));

    for (const std::vector<std::uint8_t>& bytes : {
             std::vector<std::uint8_t>{'W', 'A'},
             // A map descriptor and no header.
             std::vector<std::uint8_t>{'W', 'A', 20, 0, 1, 0, 0, 0, 0},
             // A 4-byte header of which one byte is there.
             std::vector<std::uint8_t>{'W', 'A', 20, 0, 1, 0, 0, 0, 0, 4, 0, 0, 0, 0},
             // A header whose prefix doesn't read.
             std::vector<std::uint8_t>{'W', 'A', 20, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0},
         }) {
        const auto broken = write(temp, "broken.WAgame", bytes);
        CHECK_FALSE(read_replay_facts(broken));
        CHECK_FALSE(read_logic_version(broken));
    }
}
