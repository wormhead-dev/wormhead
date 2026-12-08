// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/ui/sound.hh>

#include <catch2/catch_test_macros.hpp>

using wh::ui::Sound;
using wh::ui::sound_named;

TEST_CASE("a page names the sound of a press", "[ui]") {
    CHECK(sound_named("click") == Sound::CLICK);
    CHECK(sound_named("refused") == Sound::REFUSED);
    CHECK(sound_named("yes") == Sound::YES);
    CHECK(sound_named("no") == Sound::NO);
}

TEST_CASE("any other name is no sound, a hover's too", "[ui]") {
    CHECK_FALSE(sound_named("hover").has_value());
    CHECK_FALSE(sound_named("Click").has_value());
    CHECK_FALSE(sound_named("").has_value());
}
