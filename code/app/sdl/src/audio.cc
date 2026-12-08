// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/audio.hh>

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_init.h>

namespace wh::sdl {

Audio::Audio() : held_(SDL_InitSubSystem(SDL_INIT_AUDIO)) {}

Audio::~Audio() {
    if (held_) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
}

std::string audio_driver() {
    const char* driver = SDL_GetCurrentAudioDriver();
    return driver == nullptr ? std::string() : std::string(driver);
}

}  // namespace wh::sdl
