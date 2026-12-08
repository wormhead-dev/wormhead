// SPDX-License-Identifier: GPL-3.0-or-later
// One of the 6 team selectors a match request fills. The match's teams and scheme setup turns an active selector into a roster
// record of the settings block.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

namespace wh::sim::setup {

struct TeamChoice {
    // A name as the header carries it: 17 raw bytes below logic 10, a counted
    // string from then on.
    using Name = std::variant<std::array<std::uint8_t, 17>, std::vector<std::uint8_t>>;

    // -100..12; a negative player is a computer team
    // (SetupBlocker::COMPUTER_TEAM).
    std::int8_t player = 0;
    std::int8_t alliance = 0;
    // The rounds of this match its alliance has won; the roster record
    // keeps them too.
    std::uint8_t wins = 0;
    Name name;
    std::array<Name, 8> worm_names;
    bool speech_from_data_root = false;
    // Up to 64 bytes; the paths built from it land past the block's 0xDC00.
    std::vector<std::uint8_t> speech_bank;
    std::optional<std::uint8_t> fanfare_built_in;
    std::vector<std::uint8_t> fanfare;
    std::int8_t worm_count = 1;
    // A worm's health is energy + (25 * energy * handicap / 100) as a word
    // (a reciprocal divide).
    std::int8_t handicap = 0;
    std::uint8_t passive = 0;
    std::int8_t store_index = 0;
    std::int8_t team_weapon = 0;  // the game reads it
    std::int8_t gravestone = -1;
    // Presentation, but the match's teams and scheme setup copies them into the roster
    // records (the palettes as RGB), so they are block bytes and travel as
    // WA.exe's.
    std::array<std::uint8_t, 0x400> flag_palette{};
    std::array<std::uint8_t, 0x154> flag_pixels{};
    std::array<std::uint8_t, 0x400> grave_palette{};
    std::array<std::uint8_t, 0x300> grave_pixels{};

    friend bool operator==(const TeamChoice&, const TeamChoice&) = default;
};

}  // namespace wh::sim::setup
