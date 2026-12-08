// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <menu/stage_art.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/random.hh>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace wh::game {

// How one of a worm's moves plays its sprite.
enum class StagePlay : std::uint8_t {
    // Its frames once, first to last.
    FORWARD,
    // Once, last to first: a weapon drawn is put away as it came out.
    BACKWARD,
    // First to last and back again: a blink, a glance.
    THERE_AND_BACK,
    // One frame, for some steps.
    HOLD,
};

struct StageMove {
    ids::Sprite sprite = ids::Sprite::WBRTH1;
    StagePlay play = StagePlay::FORWARD;
    // HOLD's frame, and how long it stays.
    std::size_t frame = 0;
    std::int32_t steps = 0;

    friend bool operator==(const StageMove&, const StageMove&) = default;
};

// What a worm shows: a frame of a sprite.
struct StagePose {
    ids::Sprite sprite = ids::Sprite::WBRTH1;
    std::size_t frame = 0;

    friend bool operator==(const StagePose&, const StagePose&) = default;
};

// The stage's worm, standing where it is: it breathes as a worm at
// rest does in a match, now and then blinks or looks about, and left alone
// for half a minute starts to scratch, doze, skip or flip. Each sprite plays
// at the pace its file gives, a step being a 50th of a second.
class StageWorm {
public:
    // Left alone this many steps, a worm's fidgets grow long.
    static constexpr std::int32_t ALONE_STEPS = 1500;

    // `seed` sets when the worm fidgets and how.
    explicit StageWorm(std::uint32_t seed);

    // A step. A move whose sprite `sprites` hasn't is skipped.
    void step(const StageSprites& sprites);

    // The worm leaves what it does and makes `moves` in order; it is alone
    // no longer.
    void react(const std::vector<StageMove>& moves);

    [[nodiscard]] StagePose pose() const { return pose_; }

private:
    [[nodiscard]] std::uint32_t pick(std::uint32_t choices);
    void fidget();
    // A step of `move` with its `sprite`, and whether it goes on after it.
    [[nodiscard]] bool play(const StageMove& move, const StageSprite& sprite);
    void breathe(const StageSprites& sprites);

    math::Lcg random_;
    std::deque<StageMove> moves_;
    std::optional<StageMove> move_;
    // How far into the move in hand, in 16.16 frames, or in steps for HOLD.
    std::uint32_t played_ = 0;
    std::uint32_t breath_ = 0;
    std::int32_t fidget_in_ = 0;
    std::int32_t alone_ = 0;
    StagePose pose_;
};

}  // namespace wh::game
