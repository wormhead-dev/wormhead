// SPDX-License-Identifier: GPL-3.0-or-later
// SDL's audio on a driver the test names, for the tests of the app's sound.
// The dummy driver takes the frames in step with the clock and plays
// nothing, so a test on it opens no real device. The driver is asked for
// over whatever the environment names. Only for test executables that link
// SDL.
#pragma once

#include <wh/sdl/audio.hh>

#include <SDL3/SDL_hints.h>

namespace wh::test {

// Asks SDL for an audio driver by its name while it lives.
class AudioDriverHint {
public:
    explicit AudioDriverHint(const char* driver) {
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, driver, SDL_HINT_OVERRIDE);
    }

    AudioDriverHint(const AudioDriverHint&) = delete;
    AudioDriverHint& operator=(const AudioDriverHint&) = delete;
    AudioDriverHint(AudioDriverHint&&) = delete;
    AudioDriverHint& operator=(AudioDriverHint&&) = delete;

    ~AudioDriverHint() { SDL_ResetHint(SDL_HINT_AUDIO_DRIVER); }
};

// SDL's audio held on its dummy driver.
class DummyAudio {
public:
    // False where SDL has no dummy driver, or its audio didn't start.
    [[nodiscard]] bool held() const { return audio_.held() && sdl::audio_driver() == "dummy"; }

private:
    // The driver is asked for before SDL's audio starts, and until after it
    // ends.
    AudioDriverHint driver_{"dummy"};
    sdl::Audio audio_;
};

}  // namespace wh::test
