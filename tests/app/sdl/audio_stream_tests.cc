// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/audio.hh>
#include <wh/sdl/audio_stream.hh>

#include <support/dummy_audio.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <SDL3/SDL_hints.h>

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using wh::sdl::Audio;
using wh::sdl::audio_driver;
using wh::sdl::AudioStream;
using wh::test::AudioDriverHint;
using wh::test::DummyAudio;
using wh::testing::TempFolder;

namespace {

constexpr std::uint32_t RATE = 48000;
constexpr std::chrono::seconds LONG_ENOUGH{5};
constexpr std::chrono::milliseconds A_FEW_BUFFERS{150};

// What a source was asked for, counted on SDL's audio thread and read on the
// test's. Its lock is the source's own: the tests call the stream without
// holding it, as a stream's caller must.
class Pulls {
public:
    void pulled(std::span<std::int16_t> stereo) {
        const std::scoped_lock lock(mutex_);
        ++count_;
        odd_ = odd_ || stereo.size() % 2 != 0;
        empty_ = empty_ || stereo.empty();
        silent_ = silent_ && all_zero(stereo);
        changed_.notify_all();
    }

    [[nodiscard]] std::size_t count() {
        const std::scoped_lock lock(mutex_);
        return count_;
    }

    // Whether the count passed `before` within LONG_ENOUGH.
    [[nodiscard]] bool wait_past(std::size_t before) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, LONG_ENOUGH, [this, before] { return count_ > before; });
    }

    [[nodiscard]] bool whole_frames() {
        const std::scoped_lock lock(mutex_);
        return !odd_ && !empty_;
    }

    [[nodiscard]] bool given_silence() {
        const std::scoped_lock lock(mutex_);
        return silent_;
    }

private:
    static bool all_zero(std::span<const std::int16_t> stereo) {
        for (const std::int16_t value : stereo) {
            if (value != 0) {
                return false;
            }
        }

        return true;
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    std::size_t count_ = 0;
    bool odd_ = false;
    bool empty_ = false;
    bool silent_ = true;
};

AudioStream opened(const std::shared_ptr<Pulls>& pulls) {
    auto stream = AudioStream::open(RATE, [pulls](std::span<std::int16_t> stereo) { pulls->pulled(stereo); });
    if (!stream) {
        FAIL(stream.error());
    }

    return std::move(stream).value();
}

// A source that numbers its frames from 1: the number on the left and its
// negative on the right, then silence once it has numbered LAST of them.
class Numbered {
public:
    static constexpr std::int16_t LAST = 30000;

    void fill(std::span<std::int16_t> stereo) {
        const std::scoped_lock lock(mutex_);
        for (std::size_t at = 0; at + 1 < stereo.size() && next_ <= LAST; at += 2) {
            stereo[at] = next_;
            stereo[at + 1] = static_cast<std::int16_t>(-next_);
            ++next_;
        }

        changed_.notify_all();
    }

    // Whether `count` frames were numbered within LONG_ENOUGH.
    [[nodiscard]] bool wait_for(std::int16_t count) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, LONG_ENOUGH, [this, count] { return next_ > count; });
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::int16_t next_ = 1;
};

// The 16-bit samples of `file`, low byte first.
std::vector<std::int16_t> samples_of(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    std::vector<std::int16_t> samples;
    for (std::size_t at = 0; at + 1 < bytes.size(); at += 2) {
        const auto low = static_cast<std::uint8_t>(bytes[at]);
        const auto high = static_cast<std::uint8_t>(bytes[at + 1]);
        samples.push_back(static_cast<std::int16_t>(static_cast<std::uint16_t>(low | (high << 8U))));
    }

    return samples;
}

}  // namespace

TEST_CASE("a stream pulls whole stereo frames from its source, handed over as silence", "[audio]") {
    const DummyAudio audio;
    if (!audio.held()) {
        SKIP("no dummy audio driver");
    }

    const auto pulls = std::make_shared<Pulls>();
    const AudioStream stream = opened(pulls);
    CHECK(stream.rate() == RATE);
    CHECK_FALSE(stream.paused());
    REQUIRE(pulls->wait_past(0));
    REQUIRE(pulls->wait_past(1));
    CHECK(pulls->whole_frames());
    CHECK(pulls->given_silence());
}

TEST_CASE("a paused stream pulls nothing, and pulls again when it resumes", "[audio]") {
    const DummyAudio audio;
    if (!audio.held()) {
        SKIP("no dummy audio driver");
    }

    const auto pulls = std::make_shared<Pulls>();
    AudioStream stream = opened(pulls);
    REQUIRE(pulls->wait_past(0));

    REQUIRE(stream.pause().has_value());
    CHECK(stream.paused());
    // A pull under way when the pause came may still end.
    std::this_thread::sleep_for(A_FEW_BUFFERS);
    const std::size_t paused_at = pulls->count();
    std::this_thread::sleep_for(A_FEW_BUFFERS);
    CHECK(pulls->count() == paused_at);

    REQUIRE(stream.resume().has_value());
    CHECK_FALSE(stream.paused());
    CHECK(pulls->wait_past(paused_at));
}

TEST_CASE("a stream given another source pulls from it, and no more from the one before", "[audio]") {
    const DummyAudio audio;
    if (!audio.held()) {
        SKIP("no dummy audio driver");
    }

    const auto first = std::make_shared<Pulls>();
    const auto second = std::make_shared<Pulls>();
    AudioStream stream = opened(first);
    REQUIRE(first->wait_past(0));

    stream.set_source([second](std::span<std::int16_t> stereo) { second->pulled(stereo); });
    // The stream holds the source it pulls from, and has let the first go.
    CHECK(first.use_count() == 1);
    CHECK(second.use_count() == 2);
    const std::size_t first_at = first->count();
    REQUIRE(second->wait_past(0));
    CHECK(first->count() == first_at);
}

TEST_CASE("an empty source is silence, as a stream opens and when it is given one", "[audio]") {
    const DummyAudio audio;
    if (!audio.held()) {
        SKIP("no dummy audio driver");
    }

    auto stream = AudioStream::open(RATE, {});
    REQUIRE(stream.has_value());
    // The device asks for its frames, and gets silence.
    std::this_thread::sleep_for(A_FEW_BUFFERS);

    const auto pulls = std::make_shared<Pulls>();
    stream->set_source([pulls](std::span<std::int16_t> stereo) { pulls->pulled(stereo); });
    REQUIRE(pulls->wait_past(0));

    stream->set_source({});
    CHECK(pulls.use_count() == 1);
    const std::size_t emptied_at = pulls->count();
    std::this_thread::sleep_for(A_FEW_BUFFERS);
    CHECK(pulls->count() == emptied_at);
}

TEST_CASE("a stream closed pulls no more, and lets its source go", "[audio]") {
    const DummyAudio audio;
    if (!audio.held()) {
        SKIP("no dummy audio driver");
    }

    const auto pulls = std::make_shared<Pulls>();
    {
        const AudioStream stream = opened(pulls);
        REQUIRE(pulls->wait_past(0));
        CHECK(pulls.use_count() == 2);
    }

    CHECK(pulls.use_count() == 1);
    const std::size_t closed_at = pulls->count();
    std::this_thread::sleep_for(A_FEW_BUFFERS);
    CHECK(pulls->count() == closed_at);
}

TEST_CASE("a stream holds SDL's audio itself, so it plays on when every other hold has gone", "[audio]") {
    const AudioDriverHint driver("dummy");
    const auto pulls = std::make_shared<Pulls>();
    {
        auto audio = std::make_unique<Audio>();
        if (!audio->held() || audio_driver() != "dummy") {
            SKIP("no dummy audio driver");
        }

        AudioStream stream = opened(pulls);
        REQUIRE(pulls->wait_past(0));

        // The audio the stream opened under goes first.
        audio.reset();
        CHECK(audio_driver() == "dummy");
        CHECK(pulls->wait_past(pulls->count()));
        CHECK_FALSE(stream.paused());
        REQUIRE(stream.pause().has_value());
        CHECK(stream.paused());
    }

    // The stream's hold was the last.
    CHECK(audio_driver().empty());
    CHECK(pulls.use_count() == 1);
}

TEST_CASE("a stream opens with no other hold of SDL's audio", "[audio]") {
    const AudioDriverHint driver("dummy");
    REQUIRE(audio_driver().empty());
    const auto pulls = std::make_shared<Pulls>();
    {
        auto stream = AudioStream::open(RATE, [pulls](std::span<std::int16_t> stereo) { pulls->pulled(stereo); });
        if (!stream) {
            SKIP("no dummy audio driver: " << stream.error());
        }

        CHECK(audio_driver() == "dummy");
        CHECK(pulls->wait_past(0));
    }

    CHECK(audio_driver().empty());
}

TEST_CASE("a moved stream keeps pulling, and the one moved from only closes", "[audio]") {
    const DummyAudio audio;
    if (!audio.held()) {
        SKIP("no dummy audio driver");
    }

    const auto pulls = std::make_shared<Pulls>();
    AudioStream stream = opened(pulls);
    const AudioStream moved = std::move(stream);
    CHECK(pulls->wait_past(pulls->count()));
    CHECK(moved.rate() == RATE);

    // NOLINTBEGIN(bugprone-use-after-move,clang-analyzer-cplusplus.Move): the state a move leaves is the test.
    CHECK_FALSE(stream.paused());
    CHECK_FALSE(stream.pause().has_value());
    CHECK_FALSE(stream.resume().has_value());
    const auto dropped = std::make_shared<Pulls>();
    stream.set_source([dropped](std::span<std::int16_t> stereo) { dropped->pulled(stereo); });
    // NOLINTEND(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
    CHECK(dropped.use_count() == 1);
}

TEST_CASE("a stream opens for 8000 to 192000 frames a second, and no other rate", "[audio]") {
    const DummyAudio audio;
    if (!audio.held()) {
        SKIP("no dummy audio driver");
    }

    SECTION("the lowest and the highest open") {
        const std::uint32_t rate = GENERATE(AudioStream::LOWEST_RATE, AudioStream::HIGHEST_RATE);
        const auto stream = AudioStream::open(rate, {});
        REQUIRE(stream.has_value());
        CHECK(stream->rate() == rate);
    }

    SECTION("below and above don't, and the error says the rate") {
        const std::uint32_t rate = GENERATE(0U, AudioStream::LOWEST_RATE - 1, AudioStream::HIGHEST_RATE + 1);
        const auto stream = AudioStream::open(rate, {});
        REQUIRE_FALSE(stream.has_value());
        CHECK(stream.error().find(std::to_string(rate)) != std::string::npos);
    }
}

TEST_CASE("without an audio driver a stream doesn't open, and says why", "[audio]") {
    const AudioDriverHint driver("wh-no-such-driver");
    const auto stream = AudioStream::open(RATE, [](std::span<std::int16_t> /*stereo*/) {});
    REQUIRE_FALSE(stream.has_value());
    CHECK_FALSE(stream.error().empty());
    CHECK(audio_driver().empty());
}

// SDL's disk driver writes what the device is given to a file, at the clock's
// pace.
TEST_CASE("the frames a source writes reach the device whole and in order", "[audio]") {
    const TempFolder temp("wh-app-sdl-tests");
    const std::filesystem::path file = temp.root() / "device.raw";
    // The file's name in UTF-8, as SDL takes it.
    std::string utf8_name;
    for (const char8_t unit : file.u8string()) {
        utf8_name.push_back(static_cast<char>(unit));
    }

    REQUIRE(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, utf8_name.c_str(), SDL_HINT_OVERRIDE));
    constexpr std::int16_t ENOUGH = 2000;
    bool written = false;
    {
        const AudioDriverHint driver("disk");
        const auto numbered = std::make_shared<Numbered>();
        auto stream = AudioStream::open(RATE, [numbered](std::span<std::int16_t> stereo) { numbered->fill(stereo); });
        // Closing the stream ends SDL's audio, which closes the file.
        written = stream.has_value() && audio_driver() == "disk" && numbered->wait_for(ENOUGH);
    }

    SDL_ResetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE);
    if (!written) {
        SKIP("no disk audio driver");
    }

    // Silence while the device ran before the stream played, then the
    // frames, each once and in order, with left and right in their places.
    const std::vector<std::int16_t> samples = samples_of(file);
    REQUIRE(samples.size() % 2 == 0);
    std::size_t at = 0;
    while (at < samples.size() && samples[at] == 0 && samples[at + 1] == 0) {
        at += 2;
    }

    std::int16_t expected = 1;
    while (at < samples.size() && samples[at] == expected && samples[at + 1] == -expected) {
        ++expected;
        at += 2;
    }

    // What follows the last frame the device got is silence.
    CHECK(expected > 1);
    for (; at < samples.size(); ++at) {
        if (samples[at] != 0) {
            FAIL("a frame out of its place at sample " << at << ": " << samples[at] << " after frame "
                                                       << (expected - 1));
        }
    }
}
