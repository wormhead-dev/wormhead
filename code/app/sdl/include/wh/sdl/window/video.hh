// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <utility>

namespace wh::sdl {

class Video {
public:
    Video();

    Video(Video&& other) noexcept : held_(std::exchange(other.held_, false)) {}

    Video& operator=(Video&&) = delete;
    ~Video();

    [[nodiscard]] bool held() const { return held_; }

private:
    bool held_;
};

[[nodiscard]] std::string version();
// Empty while no Video holds the subsystem.
[[nodiscard]] std::string video_driver();

}  // namespace wh::sdl
