// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/audio.hh>

#include <support/dummy_audio.hh>

#include <catch2/catch_test_macros.hpp>

#include <utility>

using wh::sdl::Audio;
using wh::sdl::audio_driver;
using wh::test::AudioDriverHint;
using wh::test::DummyAudio;

TEST_CASE("the audio driver has a name while SDL's audio is held", "[audio]") {
    CHECK(audio_driver().empty());
    {
        const DummyAudio audio;
        if (!audio.held()) {
            SKIP("no dummy audio driver");
        }

        CHECK(audio_driver() == "dummy");
    }

    CHECK(audio_driver().empty());
}

TEST_CASE("SDL's audio stays until its last hold goes", "[audio]") {
    const AudioDriverHint driver("dummy");
    {
        const Audio first;
        if (!first.held()) {
            SKIP("no dummy audio driver");
        }

        {
            const Audio second;
            CHECK(second.held());
        }

        CHECK(audio_driver() == "dummy");
    }

    CHECK(audio_driver().empty());
}

TEST_CASE("an audio driver that isn't there leaves SDL's audio not held", "[audio]") {
    const AudioDriverHint driver("wh-no-such-driver");
    const Audio audio;
    CHECK_FALSE(audio.held());
    CHECK(audio_driver().empty());
}

TEST_CASE("a moved-from Audio no longer holds SDL's audio", "[audio]") {
    const AudioDriverHint driver("dummy");
    Audio audio;
    if (!audio.held()) {
        SKIP("no dummy audio driver");
    }

    const Audio moved = std::move(audio);
    CHECK(moved.held());
    // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move): the state a move leaves is the test.
    CHECK_FALSE(audio.held());
}
