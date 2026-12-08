// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::LoadProgress -- how far a match's loading has gone, as
// WA.exe counts it for the loading screen: one step for each part the loaders
// are done with, out of a total WA.exe sets before they start. A step that
// moves the percent 4 or more from the last one published is published: WA.exe
// draws the loading screen at it, plays its tick, and tells the other players
// of an online round.
#pragma once

#include <cstdint>
#include <optional>

namespace wh::match_engine {

// What a published step tells.
struct LoadPublished {
    // The percent done, held to 100 as WA.exe hands it on: the tick's pitch
    // and the other players' command 10.
    std::int32_t percent = 0;
    // The part done in 16.16, past 1 when the loaders make more steps than
    // the total counts: the CD icon's phase.
    std::int32_t phase = 0;

    friend bool operator==(const LoadPublished&, const LoadPublished&) = default;
};

class LoadProgress {
public:
    // The total WA.exe sets: 685 for the sprites, and with a sound system 126
    // for the effects and 56 for each of the settings' `teams` speech banks.
    // The loaders make 694 sprite steps and at most 54 a team, so the percent
    // may end past 100.
    [[nodiscard]] static std::int32_t total_steps(bool sound, std::int32_t teams);

    // Nothing done, out of `total`, which is more than 0.
    explicit LoadProgress(std::int32_t total);

    // A step done: what it publishes, or nothing when the percent is within 4
    // of the last one published. The first step always publishes.
    [[nodiscard]] std::optional<LoadPublished> advance();

    // The steps done so far.
    [[nodiscard]] std::int32_t steps() const { return step_; }

    [[nodiscard]] std::int32_t total() const { return total_; }

private:
    std::int32_t total_;
    std::int32_t step_ = 0;
    std::int32_t last_percent_;
};

}  // namespace wh::match_engine
