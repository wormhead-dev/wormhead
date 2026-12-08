// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::classic::Ambience: the water's gurgle, the crowd and the morse
// eased the way WA.exe eases them after each frame's steps.
#include <wh/audio/classic/ambience.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>

using wh::audio::classic::Ambience;
using wh::audio::classic::AmbientVolumes;
using wh::audio::classic::smooth_approach;

TEST_CASE("a smooth approach moves a tenth of the gap, at least its least step, and lands on the target",
          "[ambience]") {
    CHECK(smooth_approach(0, 0x10000, 131) == 6553);
    CHECK(smooth_approach(0x10000, 0, 458) == 0x10000 - 6553);
    // A tenth smaller than the least step: the least step.
    CHECK(smooth_approach(0, 1000, 131) == 131);
    CHECK(smooth_approach(1000, 0, 131) == 1000 - 131);
    // Within a step: the target.
    CHECK(smooth_approach(0, 100, 131) == 100);
    CHECK(smooth_approach(5, 5, 131) == 5);
    // The gap wraps as WA.exe's does: from the least to the most is a gap of
    // -1, within a step.
    CHECK(smooth_approach(std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::max(), 131) ==
          std::numeric_limits<std::int32_t>::max());
}

TEST_CASE("the water gurgles a quarter louder for each drowning worm", "[ambience]") {
    Ambience ambience;
    CHECK(ambience.update({.drowning_worms = 2}).underwater == 3276);
    CHECK(ambience.update({.drowning_worms = 2}).underwater == 3276 + (6553 * (0x8000 - 3276) >> 16));

    for (int frame = 0; frame < 200; ++frame) {
        static_cast<void>(ambience.update({.drowning_worms = 0}));
    }

    CHECK(ambience.volumes().underwater == 0);
}

TEST_CASE("the crowd swells toward 0.45 during an instant replay or when called, and fades otherwise", "[ambience]") {
    Ambience ambience;
    CHECK(ambience.update({}).crowd == 0);
    // An instant replay: the target climbs 1638 a frame, the crowd 655.
    CHECK(ambience.update({.replaying = true}).crowd == 655);
    CHECK(ambience.update({.replaying = true}).crowd == 1310);
    // Cut short, the target drops to 0 and the crowd falls 196 a frame.
    CHECK(ambience.update({.replaying = true, .replay_hurried = true}).crowd == 1310 - 196);
    // Called by the manager, whatever the replay.
    CHECK(ambience.update({.replaying = true, .replay_hurried = true, .crowd_called = true}).crowd == 1310 - 196 + 655);
    // The target passes 0.45 and comes back by 196 a frame; the crowd
    // hovers about it.
    AmbientVolumes volumes{};

    for (int frame = 0; frame < 400; ++frame) {
        volumes = ambience.update({.crowd_called = true});
    }

    CHECK(volumes.crowd > 29000);
    CHECK(volumes.crowd < 31500);

    // Not wanted, it fades to nothing and stays there.
    for (int frame = 0; frame < 400; ++frame) {
        volumes = ambience.update({});
    }

    CHECK(volumes.crowd == 0);
}

TEST_CASE("a rebuilt manager's crowd starts again from nothing; the water and the morse keep their levels",
          "[ambience]") {
    Ambience ambience;
    AmbientVolumes before{};

    for (int frame = 0; frame < 5; ++frame) {
        before = ambience.update({.drowning_worms = 1, .replaying = true, .board_long_hold = true});
    }

    REQUIRE(before.crowd == 5 * 655);
    ambience.manager_rebuilt();
    CHECK(ambience.volumes() == AmbientVolumes{.underwater = before.underwater, .crowd = 0, .morse = before.morse});
    // The target starts again from 0 too: one frame on, the crowd is 655.
    CHECK(ambience.update({.drowning_worms = 1, .replaying = true, .board_long_hold = true}).crowd == 655);
}

TEST_CASE("the morse is full at once while the board holds a long line, then fades", "[ambience]") {
    Ambience ambience;
    CHECK(ambience.update({.board_long_hold = true}).morse == 0x10000);
    CHECK(ambience.update({.board_long_hold = true}).morse == 0x10000);
    CHECK(ambience.update({}).morse == 0x10000 - 6553);

    for (int frame = 0; frame < 200; ++frame) {
        static_cast<void>(ambience.update({}));
    }

    CHECK(ambience.volumes().morse == 0);
}
