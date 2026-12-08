// SPDX-License-Identifier: GPL-3.0-or-later
#include <menu/stage_art.hh>
#include <menu/stage_worm.hh>

#include <wh/ids/sprite_ids.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

using wh::game::StagePlay;
using wh::game::StagePose;
using wh::game::StageSprite;
using wh::game::StageSprites;
using wh::game::StageWorm;
using wh::ids::Sprite;

namespace {

constexpr std::uint32_t FRAME = 0x10000;
// A frame a step, and a frame every other step.
constexpr std::uint32_t FAST = 50 * FRAME;
constexpr std::uint32_t HALF = 25 * FRAME;
constexpr std::uint32_t SEED = 7;
// A fidget comes 100 to 349 steps after the last.
constexpr std::int32_t FIRST_FIDGET_FROM = 100;
constexpr std::int32_t FIRST_FIDGET_BY = 350;

constexpr StageSprite REST{.rate = FAST, .loops = true, .there_and_back = true, .frames = 4};

StageSprite once(std::size_t frames) {
    return {.rate = FAST, .loops = false, .there_and_back = false, .frames = frames};
}

// The frames a worm shows over its next `steps` steps.
std::vector<StagePose> poses(StageWorm& worm, const StageSprites& sprites, std::size_t steps) {
    std::vector<StagePose> shown;
    shown.reserve(steps);
    for (std::size_t step = 0; step < steps; ++step) {
        worm.step(sprites);
        shown.push_back(worm.pose());
    }

    return shown;
}

std::vector<StagePose> of(Sprite sprite, const std::vector<std::size_t>& frames) {
    std::vector<StagePose> shown;
    shown.reserve(frames.size());
    for (const std::size_t frame : frames) {
        shown.push_back({.sprite = sprite, .frame = frame});
    }

    return shown;
}

// The step, from 1, at which the worm first shows a sprite other than its
// rest, within `steps`.
std::optional<std::int32_t> first_fidget(StageWorm& worm, const StageSprites& sprites, std::int32_t steps) {
    for (std::int32_t step = 1; step <= steps; ++step) {
        worm.step(sprites);
        if (worm.pose().sprite != Sprite::WBRTH1) {
            return step;
        }
    }

    return std::nullopt;
}

StageSprites with_short_fidgets() {
    StageSprites sprites{{Sprite::WBRTH1, REST}};
    for (const Sprite sprite : {Sprite::WBLINK1, Sprite::WBLINK2, Sprite::WGLNCE1, Sprite::WGLNCE2, Sprite::WOLOOK,
                                Sprite::WULOOK, Sprite::WPEEK}) {
        sprites.emplace(sprite, once(3));
    }

    return sprites;
}

StageSprites with_long_fidgets() {
    StageSprites sprites{{Sprite::WBRTH1, REST}};
    for (const Sprite sprite : {Sprite::WSCRTCH, Sprite::WLAZY, Sprite::WSKIPGO, Sprite::WBACKFLP}) {
        sprites.emplace(sprite, once(3));
    }

    return sprites;
}

}  // namespace

TEST_CASE("a stage worm at rest breathes there and back at its sprite's pace", "[game]") {
    StageWorm worm(SEED);
    CHECK(worm.pose() == StagePose{.sprite = Sprite::WBRTH1, .frame = 0});
    CHECK(poses(worm, {{Sprite::WBRTH1, REST}}, 8) == of(Sprite::WBRTH1, {0, 1, 2, 3, 2, 1, 0, 1}));

    // Half the pace holds each frame two steps.
    StageWorm slow(SEED);
    const StageSprites half{{Sprite::WBRTH1, {.rate = HALF, .loops = true, .there_and_back = true, .frames = 3}}};
    CHECK(poses(slow, half, 8) == of(Sprite::WBRTH1, {0, 0, 1, 1, 2, 2, 1, 1}));

    // A sprite without a pace of its own plays at the usual 25 frames a
    // second, and one that only loops starts over.
    StageWorm looping(SEED);
    const StageSprites loop{{Sprite::WBRTH1, {.rate = 0, .loops = true, .there_and_back = false, .frames = 2}}};
    CHECK(poses(looping, loop, 6) == of(Sprite::WBRTH1, {0, 0, 1, 1, 0, 0}));
}

TEST_CASE("a stage worm without its rest sprite keeps the frame it has", "[game]") {
    StageWorm worm(SEED);
    CHECK(poses(worm, {}, 3) == of(Sprite::WBRTH1, {0, 0, 0}));
}

TEST_CASE("a stage worm that reacts makes its moves in order, and breathes again", "[game]") {
    const StageSprites sprites{{Sprite::WBRTH1, REST}, {Sprite::WBAZLNK, once(4)}, {Sprite::WBAZ, once(32)}};
    StageWorm worm(SEED);
    worm.react({{.sprite = Sprite::WBAZLNK, .play = StagePlay::FORWARD},
                {.sprite = Sprite::WBAZ, .play = StagePlay::HOLD, .frame = 16, .steps = 3},
                {.sprite = Sprite::WBAZLNK, .play = StagePlay::BACKWARD}});

    CHECK(poses(worm, sprites, 4) == of(Sprite::WBAZLNK, {0, 1, 2, 3}));
    CHECK(poses(worm, sprites, 3) == of(Sprite::WBAZ, {16, 16, 16}));
    CHECK(poses(worm, sprites, 4) == of(Sprite::WBAZLNK, {3, 2, 1, 0}));
    CHECK(poses(worm, sprites, 2) == of(Sprite::WBRTH1, {0, 1}));
}

TEST_CASE("a stage worm's move plays there and back, and holds no frame past its sprite's last", "[game]") {
    const StageSprites sprites{{Sprite::WBRTH1, REST}, {Sprite::WPEEK, once(3)}, {Sprite::WBAZ, once(5)}};
    StageWorm worm(SEED);
    worm.react({{.sprite = Sprite::WPEEK, .play = StagePlay::THERE_AND_BACK},
                {.sprite = Sprite::WBAZ,
                 .play = StagePlay::HOLD,
                 .frame = std::numeric_limits<std::size_t>::max(),
                 .steps = 2}});

    CHECK(poses(worm, sprites, 5) == of(Sprite::WPEEK, {0, 1, 2, 1, 0}));
    CHECK(poses(worm, sprites, 2) == of(Sprite::WBAZ, {4, 4}));
    CHECK(poses(worm, sprites, 1) == of(Sprite::WBRTH1, {0}));
}

TEST_CASE("a stage worm skips a move it has no sprite for", "[game]") {
    const StageSprites sprites{{Sprite::WBRTH1, REST}, {Sprite::WSELECT, once(2)}};
    StageWorm worm(SEED);
    worm.react({{.sprite = Sprite::WWINNER, .play = StagePlay::FORWARD},
                {.sprite = Sprite::WSELECT, .play = StagePlay::FORWARD},
                {.sprite = Sprite::WAIRLNK, .play = StagePlay::BACKWARD}});

    CHECK(poses(worm, sprites, 2) == of(Sprite::WSELECT, {0, 1}));
    CHECK(poses(worm, sprites, 1) == of(Sprite::WBRTH1, {0}));
}

TEST_CASE("a new reaction takes the place of the one a stage worm is at", "[game]") {
    const StageSprites sprites{{Sprite::WBRTH1, REST}, {Sprite::WSELECT, once(4)}, {Sprite::WWINNER, once(2)}};
    StageWorm worm(SEED);
    worm.react({{.sprite = Sprite::WSELECT, .play = StagePlay::FORWARD}});
    CHECK(poses(worm, sprites, 2) == of(Sprite::WSELECT, {0, 1}));

    worm.react({{.sprite = Sprite::WWINNER, .play = StagePlay::FORWARD}});
    CHECK(poses(worm, sprites, 2) == of(Sprite::WWINNER, {0, 1}));
    CHECK(poses(worm, sprites, 1) == of(Sprite::WBRTH1, {0}));
}

TEST_CASE("a stage worm at rest fidgets now and then, and breathes on after", "[game]") {
    const StageSprites sprites = with_short_fidgets();
    StageWorm worm(SEED);
    const auto first = first_fidget(worm, sprites, FIRST_FIDGET_BY);
    REQUIRE(first.has_value());
    CHECK(first.value() > FIRST_FIDGET_FROM);

    // A blink or a glance of three frames there and back is five steps.
    const std::vector<StagePose> after = poses(worm, sprites, 5);
    CHECK(after.at(3).sprite != Sprite::WBRTH1);
    CHECK(after.at(4).sprite == Sprite::WBRTH1);
}

TEST_CASE("stage worms of different seeds don't fidget in step", "[game]") {
    const StageSprites sprites = with_short_fidgets();
    StageWorm one(1);
    StageWorm other(2);
    CHECK(first_fidget(one, sprites, FIRST_FIDGET_BY) != first_fidget(other, sprites, FIRST_FIDGET_BY));
}

TEST_CASE("a stage worm left alone half a minute starts on the long fidgets, until it reacts", "[game]") {
    // Only the long fidgets have sprites, so nothing else shows.
    constexpr std::int32_t LONG_ENOUGH = 20000;
    const StageSprites sprites = with_long_fidgets();
    StageWorm worm(SEED);
    CHECK_FALSE(first_fidget(worm, sprites, StageWorm::ALONE_STEPS - 1));
    CHECK(first_fidget(worm, sprites, LONG_ENOUGH));

    // A reaction, here one with nothing to do, and it is alone no longer.
    worm.react({});
    CHECK_FALSE(first_fidget(worm, sprites, StageWorm::ALONE_STEPS - 1));
    CHECK(first_fidget(worm, sprites, LONG_ENOUGH));
}
