// SPDX-License-Identifier: GPL-3.0-or-later
// SDL's disk audio driver, for the tests that hear what the app's sound
// plays: the device writes the frames it is given to a file, 16-bit stereo
// at the app's 44100 frames a second, at the clock's pace. SDL keeps the
// file to itself while its audio runs, so a test reads it once the last
// hold of SDL's audio has gone. Only for test executables that link SDL.
#pragma once

#include <wh/sdl/audio.hh>

#include <support/dummy_audio.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_hints.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <ios>
#include <iterator>
#include <ratio>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace wh::test {

// The device's frames: 16-bit stereo at the app's rate.
inline constexpr std::size_t DISK_RATE = 44100;
inline constexpr std::size_t DISK_CHANNELS = 2;
inline constexpr std::size_t DISK_SAMPLE_BYTES = sizeof(std::int16_t);
inline constexpr std::size_t DISK_FRAME_BYTES = DISK_CHANNELS * DISK_SAMPLE_BYTES;

// SDL's audio asked for on its disk driver, writing to `file`, while it lives.
class DiskAudio {
public:
    explicit DiskAudio(const std::filesystem::path& file) : file_(file) {
        // The file's name in UTF-8, as SDL takes it.
        std::string name;
        for (const char8_t unit : file.u8string()) {
            name.push_back(static_cast<char>(unit));
        }

        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, name.c_str(), SDL_HINT_OVERRIDE);
        // The app's own frames, so the device is given them as they are.
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_FORMAT, "S16", SDL_HINT_OVERRIDE);
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_FREQUENCY, std::to_string(DISK_RATE).c_str(), SDL_HINT_OVERRIDE);
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_CHANNELS, std::to_string(DISK_CHANNELS).c_str(), SDL_HINT_OVERRIDE);
    }

    DiskAudio(const DiskAudio&) = delete;
    DiskAudio& operator=(const DiskAudio&) = delete;
    DiskAudio(DiskAudio&&) = delete;
    DiskAudio& operator=(DiskAudio&&) = delete;

    ~DiskAudio() {
        for (const char* hint : {SDL_HINT_AUDIO_DISK_OUTPUT_FILE, SDL_HINT_AUDIO_FORMAT, SDL_HINT_AUDIO_FREQUENCY,
                                 SDL_HINT_AUDIO_CHANNELS}) {
            SDL_ResetHint(hint);
        }
    }

    // Long enough for the device to play what it was given: a sound's frames
    // and a few of the device's buffers. That long by the frames the device
    // writes from now, not by the clock, as a device can take a while to open
    // or to start on a busy machine. Without the disk driver, that long by the
    // clock. A device that writes nothing for MOST_WAIT fails the test, and
    // is waited for by the clock from then on.
    void let_play() const {
        constexpr std::chrono::milliseconds LONG_ENOUGH{300};
        constexpr std::chrono::seconds MOST_WAIT{10};
        constexpr std::chrono::milliseconds POLL{10};
        constexpr std::uintmax_t LONG_ENOUGH_BYTES = DISK_RATE * DISK_FRAME_BYTES *
                                                     static_cast<std::uintmax_t>(LONG_ENOUGH.count()) /
                                                     static_cast<std::uintmax_t>(std::milli::den);
        if (stalled_ || sdl::audio_driver() != "disk") {
            std::this_thread::sleep_for(LONG_ENOUGH);
            return;
        }

        const std::uintmax_t from = written();
        const auto give_up = std::chrono::steady_clock::now() + MOST_WAIT;
        while (written() < from + LONG_ENOUGH_BYTES) {
            if (std::chrono::steady_clock::now() >= give_up) {
                stalled_ = true;
                FAIL_CHECK("the disk device wrote too little in " << MOST_WAIT.count() << " s: " << written() - from
                                                                  << " bytes of " << LONG_ENOUGH_BYTES);
                return;
            }

            std::this_thread::sleep_for(POLL);
        }
    }

private:
    // How many bytes the device has written so far; none before its file is
    // made.
    [[nodiscard]] std::uintmax_t written() const {
        std::error_code error;
        const std::uintmax_t size = std::filesystem::file_size(file_, error);
        return error ? 0 : size;
    }

    std::filesystem::path file_;
    AudioDriverHint driver_{"disk"};
    mutable bool stalled_ = false;
};

// What a device on the disk driver was given.
struct Heard {
    std::size_t frames = 0;
    // The level of each sound in order: a run of frames at one level that
    // isn't silence, once. A frame whose left and right differ is a sound of
    // its own, at the level of its left.
    std::vector<std::int16_t> sounds;
    // Whether every frame had the same on both sides.
    bool centred = true;
    // The level of the first frame and of the last.
    std::int16_t first = 0;
    std::int16_t last = 0;
};

// What the device that wrote `file` was given.
inline Heard heard_in(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    const auto sample_at = [&bytes](std::size_t at) {
        const auto low = static_cast<std::uint8_t>(bytes[at]);
        const auto high = static_cast<std::uint8_t>(bytes[at + 1]);
        return static_cast<std::int16_t>(static_cast<std::uint16_t>(low | (high << 8U)));
    };

    Heard heard;
    std::int16_t last = 0;
    for (std::size_t at = 0; at + DISK_FRAME_BYTES <= bytes.size(); at += DISK_FRAME_BYTES) {
        const std::int16_t left = sample_at(at);
        const std::int16_t right = sample_at(at + DISK_SAMPLE_BYTES);
        heard.centred = heard.centred && left == right;
        if (left != 0 && left != last) {
            heard.sounds.push_back(left);
        }

        if (heard.frames == 0) {
            heard.first = left;
        }

        last = left;
        heard.last = left;
        ++heard.frames;
    }

    return heard;
}

}  // namespace wh::test
