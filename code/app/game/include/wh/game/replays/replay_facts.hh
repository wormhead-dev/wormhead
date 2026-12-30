// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace wh::game {

// A team of a recording.
struct ReplayTeam {
    std::string name;
    // 0 to 5: the teams of one alliance play on one side, in one colour.
    std::int32_t alliance = 0;
    std::int32_t worms = 0;

    friend bool operator==(const ReplayTeam&, const ReplayTeam&) = default;
};

// What a recording's file tells of its match before it's played.
struct ReplayFacts {
    std::int32_t logic_version = 0;
    // Whether the game that recorded it is 3.8.1, as its build stamp says.
    bool made_by_3_8_1 = false;
    // Whether its match has WORMHEAD rules: only WORMHEAD records and plays it.
    bool wormhead = false;
    // In the order of their slots.
    std::vector<ReplayTeam> teams;
    // How long the recorded match runs, in milliseconds; none when WA runs
    // the frames between turns itself (protocol::wagame::engine_runs_frames),
    // since such a file holds only the turns' frames, or when its commands
    // don't read.
    std::optional<std::uint64_t> length_ms;

    friend bool operator==(const ReplayFacts&, const ReplayFacts&) = default;
};

// Whether a recording of `logic_version` is too old to be played: below
// logic version 33 a match's checksums and its art take in the GfxC archive,
// which isn't read.
[[nodiscard]] bool too_old(std::int32_t logic_version);

// The facts of the recording `file`; none when it doesn't open or doesn't
// read as a recording.
[[nodiscard]] std::optional<ReplayFacts> read_replay_facts(const std::filesystem::path& file);

// The logic version of the recording `file`, which only the start of the
// file is read for; none when it doesn't open or doesn't read as a
// recording.
[[nodiscard]] std::optional<std::int32_t> read_logic_version(const std::filesystem::path& file);

}  // namespace wh::game
