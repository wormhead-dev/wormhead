// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::MusicPlayer: the playlist, sudden death's loop, the tracks read
// as the game reads a stream, and the level.
#include <wh/audio/music/music_player.hh>

#include <support/wave_files.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

using wh::audio::MusicPlayer;
using wh::audio::MusicSink;
using wh::audio::MusicStart;
using wh::audio::test::Folder;
using wh::audio::test::samples16;
using wh::audio::test::wave;

namespace {

class FakeSink final : public MusicSink {
public:
    std::vector<MusicStart> plays;
    int stops = 0;
    std::vector<std::int32_t> levels;
    bool sounding = false;

    void play(const MusicStart& music) override {
        plays.push_back(music);
        sounding = true;
    }

    void stop() override {
        ++stops;
        sounding = false;
    }

    void set_music_level(std::int32_t level) override { levels.push_back(level); }

    [[nodiscard]] bool music_playing() const override { return sounding; }
};

const std::string FOLDER = "DATA\\Streams";

// 16-bit stereo tracks of `frames` frames, track n's samples all n.
Folder tracks(std::size_t frames) {
    Folder files;
    const std::vector<std::string> names{"ingame-01-generic.wav", "ingame-02-cavern.wav", "ingame-03-jungle.wav",
                                         "suddendeath1-loop.wav"};
    for (std::size_t index = 0; index < names.size(); ++index) {
        files.add(
            FOLDER + "\\" + names[index],
            wave({.channels = 2,
                  .rate = 22050,
                  .data = samples16(std::vector<std::int16_t>(frames * 2, static_cast<std::int16_t>(index + 1)))}));
    }

    return files;
}

}  // namespace

TEST_CASE("a playlist starts its first track at once, its last 256 bytes unplayed", "[music]") {
    const Folder files = tracks(1000);
    FakeSink sink;
    MusicPlayer player(files.source(), FOLDER, sink);
    player.start(std::vector<std::int32_t>{2, 1});
    REQUIRE(sink.plays.size() == 1);
    CHECK(player.track() == 2);
    CHECK(sink.plays[0].end == 1000 - 256 / 4);
    CHECK_FALSE(sink.plays[0].loop);
    CHECK(sink.plays[0].loop_start == 1);
    CHECK(sink.plays[0].level == 0);
    CHECK(sink.plays[0].pcm->at(0, 0) == 2);
    // An empty playlist changes nothing.
    player.start({});
    CHECK(sink.plays.size() == 1);
}

TEST_CASE("a player stops its stream as it goes, and is never copied or moved", "[music]") {
    STATIC_CHECK_FALSE(std::is_copy_constructible_v<MusicPlayer>);
    STATIC_CHECK_FALSE(std::is_move_constructible_v<MusicPlayer>);
    const Folder files = tracks(1000);
    FakeSink sink;
    {
        MusicPlayer player(files.source(), FOLDER, sink);
        player.start(std::vector<std::int32_t>{1});
        REQUIRE(sink.sounding);
    }
    CHECK(sink.stops == 1);
    CHECK_FALSE(sink.sounding);
    // One that never opened a track has nothing to stop.
    {
        const MusicPlayer idle(files.source(), FOLDER, sink);
    }
    CHECK(sink.stops == 1);
}

TEST_CASE("a turn's start moves the playlist on only once its track has ended, round and round", "[music]") {
    const Folder files = tracks(1000);
    FakeSink sink;
    MusicPlayer player(files.source(), FOLDER, sink);
    player.turn_started();
    CHECK(sink.plays.empty());
    player.start(std::vector<std::int32_t>{1, 3});
    player.turn_started();
    CHECK(player.track() == 1);
    sink.sounding = false;
    player.turn_started();
    CHECK(player.track() == 3);
    sink.sounding = false;
    player.turn_started();
    CHECK(player.track() == 1);
    // Opening a track stops the stream before it.
    CHECK(sink.stops == 2);
}

TEST_CASE("a playlist keeps 32 tracks", "[music]") {
    const Folder files = tracks(1000);
    FakeSink sink;
    MusicPlayer player(files.source(), FOLDER, sink);
    std::vector<std::int32_t> many(40, 1);
    many[32] = 2;
    player.start(many);

    for (int turn = 0; turn < 32; ++turn) {
        sink.sounding = false;
        player.turn_started();
        CHECK(player.track() == 1);
    }
}

TEST_CASE("sudden death loops its track and forgets the playlist", "[music]") {
    const Folder files = tracks(1000);
    FakeSink sink;
    MusicPlayer player(files.source(), FOLDER, sink);
    player.start(std::vector<std::int32_t>{1, 2});
    player.play_looped(13);
    CHECK(player.track() == 13);
    CHECK(sink.plays.back().loop);
    sink.sounding = false;
    player.turn_started();
    CHECK(player.track() == 13);
}

TEST_CASE("a track that cannot be read, or that DirectSound would refuse, leaves silence", "[music]") {
    Folder files = tracks(1000);
    const wh::audio::test::Bytes long_data(1024, 0);
    files.add(FOLDER + "\\ingame-04-battlezone.wav", {1, 2, 3});
    files.add(FOLDER + "\\ingame-05-forest.wav", wave({.channels = 3, .rate = 22050, .data = long_data}));
    files.add(FOLDER + "\\ingame-06-weird-alien-plan.wav",
              wave({.channels = 1, .rate = 22050, .bits = 24, .data = long_data}));
    files.add(FOLDER + "\\ingame-07-outerspace.wav", wave({.channels = 1, .rate = 50, .data = long_data}));
    files.add(FOLDER + "\\ingame-08-desert.wav", wave({.channels = 1, .rate = 300000, .data = long_data}));
    wh::audio::test::Bytes misaligned = wave({.channels = 1, .rate = 22050, .data = long_data});
    misaligned[32] = 4;  // the block align, which should be 2
    files.add(FOLDER + "\\ingame-09-hell.wav", misaligned);

    for (const std::int32_t track : {0, 4, 5, 6, 7, 8, 9, 10}) {
        FakeSink sink;
        MusicPlayer player(files.source(), FOLDER, sink);
        player.start(std::vector<std::int32_t>{1});
        player.play_looped(track);
        CHECK(player.track() == 0);
        CHECK(sink.plays.size() == 1);
        // The stream before it stopped all the same, and no level is set.
        CHECK(sink.stops == 1);
        player.set_volume(0x8000);
        CHECK(sink.levels.empty());
    }
}

TEST_CASE("the level follows WA.exe's table, clamped to 0..1, only with a stream open", "[music]") {
    const Folder files = tracks(1000);
    FakeSink sink;
    MusicPlayer player(files.source(), FOLDER, sink);
    player.set_volume(0x8000);
    CHECK(sink.levels.empty());
    player.start(std::vector<std::int32_t>{1});
    player.set_volume(0x8000);
    player.set_volume(-1);
    player.set_volume(0x20000);
    CHECK(sink.levels == std::vector<std::int32_t>{-1000, -10000, 0});
}

TEST_CASE("stopping closes a stream that plays; a finished one stays open", "[music]") {
    const Folder files = tracks(1000);
    FakeSink sink;
    MusicPlayer player(files.source(), FOLDER, sink);
    player.start(std::vector<std::int32_t>{1});
    sink.sounding = false;
    player.stop();
    CHECK(sink.stops == 0);
    player.set_volume(0x10000);
    CHECK(sink.levels.size() == 1);
    sink.sounding = true;
    player.stop();
    CHECK(sink.stops == 1);
    CHECK(player.track() == 0);
    player.set_volume(0x10000);
    CHECK(sink.levels.size() == 1);
}

TEST_CASE("an 8-bit mono track plays, its loop starting 4 frames in", "[music]") {
    Folder files;
    files.add(FOLDER + "\\ingame-10-mech-workshop.wav",
              wave({.channels = 1, .rate = 11025, .bits = 8, .data = wh::audio::test::Bytes(1000, 0x80)}));
    FakeSink sink;
    MusicPlayer player(files.source(), FOLDER, sink);
    player.play_looped(10);
    REQUIRE(sink.plays.size() == 1);
    CHECK(player.track() == 10);
    CHECK(sink.plays[0].end == 1000 - 256);
    CHECK(sink.plays[0].loop_start == 4);
}

TEST_CASE("a copied MusicPlayer keeps its track and plays on its own sink", "[music]") {
    const Folder files = tracks(1000);
    FakeSink one;
    FakeSink two;
    MusicPlayer player(files.source(), FOLDER, one);
    player.start(std::vector<std::int32_t>{2, 1});
    MusicPlayer copy(player, two);
    CHECK(copy.track() == 2);
    // Its stop goes to the copy's sink, not the original's.
    two.sounding = true;
    const int original_stops = one.stops;
    copy.stop();
    CHECK(one.stops == original_stops);
    CHECK(two.stops == 1);
    CHECK(copy.track() == 0);
}
