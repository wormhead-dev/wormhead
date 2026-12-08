// SPDX-License-Identifier: GPL-3.0-or-later
// A test that opens the app's sound makes none on the machine that runs it:
// every test executable asks SDL for its dummy audio driver, which takes the
// frames in step with the clock and plays nothing. SDL reads the request
// from the environment as it starts its audio, so this needs no SDL here,
// and the tests of libraries without SDL carry it at no cost. A test that
// wants another driver sets SDL's hint with SDL_HINT_OVERRIDE.
#include <cstdlib>

namespace {

struct SilentAudio {
    SilentAudio() noexcept {
#ifdef _WIN32
        _putenv_s("SDL_AUDIO_DRIVER", "dummy");
#else
        // NOLINTNEXTLINE(concurrency-mt-unsafe): before main, with one thread.
        setenv("SDL_AUDIO_DRIVER", "dummy", 1);
#endif
    }
};

const SilentAudio SILENT_AUDIO;

}  // namespace
