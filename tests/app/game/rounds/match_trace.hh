// SPDX-License-Identifier: GPL-3.0-or-later
// The checksums a match goes through, as it was played and as the recording it
// saved plays it again.
#pragma once

#include <wh/controls/devices/devices.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/rounds/recording_name.hh>
#include <wh/protocol/wagame.hh>

#include <support/installed_schemes.hh>
#include <support/match_access.hh>
#include <support/synthetic_game.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <iterator>
#include <map>
#include <utility>

namespace wh::game::testing {

// The match's checksum at each of its frames. An instant replay plays a turn's
// frames once more, to the same match.
class MatchTrace {
public:
    // The match as it is now.
    void see(const Match& match) { checksums_.try_emplace(test::MatchAccess::frame_number(match), match.checksum()); }

    [[nodiscard]] const std::map<std::uint32_t, std::uint32_t>& checksums() const { return checksums_; }

    [[nodiscard]] std::uint32_t last_frame() const { return checksums_.empty() ? 0 : checksums_.rbegin()->first; }

private:
    std::map<std::uint32_t, std::uint32_t> checksums_;
};

// The file `match` saves its recording to in the User\Games of `game`.
[[nodiscard]] inline std::filesystem::path saved_recording(const match_setup::test::SyntheticGame& game, Match& match) {
    const auto saved = match.save_recording();
    REQUIRE(saved.has_value());
    REQUIRE(saved->has_value());
    return game.folder().root() / "User" / "Games" / saved->value().name;
}

[[nodiscard]] inline protocol::wagame::File recording_file(const match_setup::test::SyntheticGame& game,
                                                           const std::filesystem::path& file) {
    const auto bytes = game.folder().read(std::format("User\\Games\\{}", file.filename().string()));
    REQUIRE(bytes.has_value());
    auto parsed = protocol::wagame::parse(bytes.value());
    REQUIRE(parsed.has_value());
    return std::move(*parsed);
}

// Plays the recording in `file` until it ends or comes to the last frame of
// `live`, the match it is of, sees that it goes through the same checksums, and
// tells the last of the frames it came to. A live match that waits at the gate
// of its first round has run to it before a test can see it, so its trace has
// no frame 0 to compare the start with: there the frames from the gate on tell.
inline std::uint32_t check_plays_back(const match_setup::test::SyntheticGame& game, const std::filesystem::path& file,
                                      const MatchTrace& live) {
    constexpr std::uint64_t HOUR_MS = std::uint64_t{60} * 60 * 1000;
    auto replay = Match::load(file, game.folder().root(), wh::testing::folder_builtin_schemes(game.folder().root()),
                              controls::default_bindings());
    CAPTURE(replay.error_or("it loads"));
    REQUIRE(replay.has_value());
    if (const auto start = live.checksums().find(0); start != live.checksums().end()) {
        CHECK(replay->checksum() == start->second);
    }

    controls::Devices devices;
    std::uint32_t last = 0;
    std::ptrdiff_t compared = 0;
    for (std::uint64_t now = 0; now <= HOUR_MS && !replay->end() && last < live.last_frame();
         now += FrameClock::FRAME_MS) {
        replay->advance(now, devices);
        const std::uint32_t frame = test::MatchAccess::frame_number(*replay);
        const auto then = live.checksums().find(frame);
        if (frame <= last || then == live.checksums().end()) {
            continue;
        }

        CAPTURE(frame);
        REQUIRE(replay->checksum() == then->second);
        last = frame;
        ++compared;
    }

    // It went through all of them up to there.
    CHECK(compared == std::distance(live.checksums().upper_bound(0), live.checksums().upper_bound(last)));
    return last;
}

}  // namespace wh::game::testing
