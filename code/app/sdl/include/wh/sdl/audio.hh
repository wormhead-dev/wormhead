// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <utility>

namespace wh::sdl {

// SDL's audio, held while this lives. SDL counts the holds, so its audio
// stays until the last one goes.
class Audio {
public:
    Audio();

    Audio(Audio&& other) noexcept : held_(std::exchange(other.held_, false)) {}

    Audio& operator=(Audio&&) = delete;
    ~Audio();

    [[nodiscard]] bool held() const { return held_; }

private:
    bool held_;
};

// Empty while no Audio holds the subsystem.
[[nodiscard]] std::string audio_driver();

}  // namespace wh::sdl
